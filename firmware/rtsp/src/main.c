/*
 * ============================================================================
 * main.c — T31 RTSP Streaming Server Entry Point
 * ============================================================================
 * Lightweight RTSP server for Ingenic T31-based IP cameras.
 * Interfaces directly with the T31's hardware ISP and encoder to provide
 * low-latency H.264/H.265 streams over RTSP.
 *
 * Stream URLs:
 *   rtsp://<ip>:554/stream0  — Main stream (1080p/2K, 25fps)
 *   rtsp://<ip>:554/stream1  — Sub stream (360p, 15fps)
 *
 * Build: mipsel-linux-gnu-gcc -o rtsp_server main.c rtsp_server.c
 *        video_pipeline.c encoder.c config.c -lpthread -limp -lalog
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <getopt.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>

#include "rtsp_server.h"
#include "video_pipeline.h"
#include "encoder.h"
#include "config.h"

/* ── Globals ────────────────────────────────────────────────────────────── */

static volatile int g_running = 1;
static rtsp_config_t g_config;
static video_pipeline_t g_pipeline;
static rtsp_server_t g_server;

/* ── Signal Handlers ────────────────────────────────────────────────────── */

static void signal_handler(int signo)
{
    switch (signo) {
    case SIGINT:
        fprintf(stderr, "\n[MAIN] Received SIGINT, shutting down...\n");
        g_running = 0;
        break;
    case SIGTERM:
        fprintf(stderr, "[MAIN] Received SIGTERM, shutting down...\n");
        g_running = 0;
        break;
    case SIGHUP:
        fprintf(stderr, "[MAIN] Received SIGHUP, reloading config...\n");
        /* TODO: Implement config reload */
        break;
    default:
        break;
    }
}

static void setup_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    /* Ignore broken pipe (client disconnect) */
    signal(SIGPIPE, SIG_IGN);
}

/* ── Daemonize ──────────────────────────────────────────────────────────── */

static int daemonize(void)
{
    pid_t pid;

    pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }
    if (pid > 0) {
        /* Parent exits */
        exit(0);
    }

    /* Create new session */
    if (setsid() < 0) {
        perror("setsid");
        return -1;
    }

    /* Redirect stdio to /dev/null */
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > 2) close(fd);
    }

    /* Write PID file */
    FILE *pf = fopen("/var/run/rtsp_server.pid", "w");
    if (pf) {
        fprintf(pf, "%d\n", getpid());
        fclose(pf);
    }

    return 0;
}

/* ── Usage ──────────────────────────────────────────────────────────────── */

static void print_usage(const char *prog)
{
    printf("T31 RTSP Streaming Server v1.0\n");
    printf("Usage: %s [options]\n", prog);
    printf("\n");
    printf("Options:\n");
    printf("  -c, --config <file>    Configuration file (default: /etc/rtsp.conf)\n");
    printf("  -p, --port <port>      RTSP port (default: 554)\n");
    printf("  -s, --sensor <name>    Sensor name: gc2053, sc2336 (default: gc2053)\n");
    printf("  -d, --daemon           Run as daemon\n");
    printf("  -v, --verbose          Verbose logging\n");
    printf("  -h, --help             Show this help\n");
    printf("\n");
    printf("Stream URLs:\n");
    printf("  rtsp://<ip>:%d/stream0  Main stream (high resolution)\n", 554);
    printf("  rtsp://<ip>:%d/stream1  Sub stream (low resolution)\n", 554);
    printf("\n");
}

static void print_banner(void)
{
    printf("\n");
    printf("╔═══════════════════════════════════════════╗\n");
    printf("║     T31 RTSP Streaming Server v1.0       ║\n");
    printf("║     Ingenic T31 Custom Firmware           ║\n");
    printf("╚═══════════════════════════════════════════╝\n");
    printf("\n");
}

/* ── Main ───────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    int ret;
    int daemon_mode = 0;
    const char *config_file = "/etc/rtsp.conf";

    /* Parse command line options */
    static struct option long_options[] = {
        {"config",  required_argument, 0, 'c'},
        {"port",    required_argument, 0, 'p'},
        {"sensor",  required_argument, 0, 's'},
        {"daemon",  no_argument,       0, 'd'},
        {"verbose", no_argument,       0, 'v'},
        {"help",    no_argument,       0, 'h'},
        {0, 0, 0, 0}
    };

    /* Initialize default config */
    config_init_defaults(&g_config);

    int opt;
    while ((opt = getopt_long(argc, argv, "c:p:s:dvh", long_options, NULL)) != -1) {
        switch (opt) {
        case 'c':
            config_file = optarg;
            break;
        case 'p':
            g_config.rtsp_port = atoi(optarg);
            break;
        case 's':
            strncpy(g_config.sensor_name, optarg, sizeof(g_config.sensor_name) - 1);
            break;
        case 'd':
            daemon_mode = 1;
            break;
        case 'v':
            g_config.verbose = 1;
            break;
        case 'h':
            print_usage(argv[0]);
            return 0;
        default:
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!daemon_mode) {
        print_banner();
    }

    /* Load configuration file */
    ret = config_load(&g_config, config_file);
    if (ret < 0) {
        fprintf(stderr, "[MAIN] Warning: Could not load config file '%s', using defaults\n",
                config_file);
    } else {
        fprintf(stderr, "[MAIN] Configuration loaded from: %s\n", config_file);
    }

    /* Setup signal handlers */
    setup_signals();

    /* Daemonize if requested */
    if (daemon_mode) {
        if (daemonize() < 0) {
            fprintf(stderr, "[MAIN] Failed to daemonize\n");
            return 1;
        }
    }

    /* ── Initialize Video Pipeline ── */
    fprintf(stderr, "[MAIN] Initializing video pipeline...\n");
    fprintf(stderr, "[MAIN]   Sensor: %s\n", g_config.sensor_name);
    fprintf(stderr, "[MAIN]   Stream 0: %dx%d @ %d fps (%s, %d kbps)\n",
            g_config.stream[0].width, g_config.stream[0].height,
            g_config.stream[0].fps, g_config.stream[0].codec,
            g_config.stream[0].bitrate);
    if (g_config.stream[1].enabled) {
        fprintf(stderr, "[MAIN]   Stream 1: %dx%d @ %d fps (%s, %d kbps)\n",
                g_config.stream[1].width, g_config.stream[1].height,
                g_config.stream[1].fps, g_config.stream[1].codec,
                g_config.stream[1].bitrate);
    }

    ret = video_pipeline_init(&g_pipeline, &g_config);
    if (ret < 0) {
        fprintf(stderr, "[MAIN] Failed to initialize video pipeline: %d\n", ret);
        goto cleanup;
    }
    fprintf(stderr, "[MAIN] Video pipeline initialized\n");

    /* ── Start Video Pipeline ── */
    ret = video_pipeline_start(&g_pipeline);
    if (ret < 0) {
        fprintf(stderr, "[MAIN] Failed to start video pipeline: %d\n", ret);
        goto cleanup_pipeline;
    }
    fprintf(stderr, "[MAIN] Video pipeline started\n");

    /* ── Initialize RTSP Server ── */
    fprintf(stderr, "[MAIN] Starting RTSP server on port %d...\n", g_config.rtsp_port);

    ret = rtsp_server_init(&g_server, &g_config, &g_pipeline);
    if (ret < 0) {
        fprintf(stderr, "[MAIN] Failed to initialize RTSP server: %d\n", ret);
        goto cleanup_pipeline;
    }

    /* ── Start RTSP Server ── */
    ret = rtsp_server_start(&g_server);
    if (ret < 0) {
        fprintf(stderr, "[MAIN] Failed to start RTSP server: %d\n", ret);
        goto cleanup_server;
    }

    fprintf(stderr, "[MAIN] ══════════════════════════════════════\n");
    fprintf(stderr, "[MAIN]  RTSP server is running!\n");
    fprintf(stderr, "[MAIN]  Stream 0: rtsp://0.0.0.0:%d/stream0\n", g_config.rtsp_port);
    if (g_config.stream[1].enabled) {
        fprintf(stderr, "[MAIN]  Stream 1: rtsp://0.0.0.0:%d/stream1\n", g_config.rtsp_port);
    }
    fprintf(stderr, "[MAIN] ══════════════════════════════════════\n");

    /* ── Main Loop ── */
    while (g_running) {
        /* The RTSP server runs in its own threads.
         * Main thread just watches for signals and handles housekeeping. */
        sleep(1);

        /* Periodic health check */
        if (g_config.verbose) {
            rtsp_server_stats_t stats;
            rtsp_server_get_stats(&g_server, &stats);
            fprintf(stderr, "[MAIN] Clients: %d, Frames: %lu, Bytes: %lu\n",
                    stats.active_clients, stats.total_frames, stats.total_bytes);
        }
    }

    fprintf(stderr, "[MAIN] Shutting down...\n");

cleanup_server:
    rtsp_server_stop(&g_server);
    rtsp_server_destroy(&g_server);

cleanup_pipeline:
    video_pipeline_stop(&g_pipeline);
    video_pipeline_destroy(&g_pipeline);

cleanup:
    /* Remove PID file */
    unlink("/var/run/rtsp_server.pid");

    fprintf(stderr, "[MAIN] Shutdown complete\n");
    return 0;
}
