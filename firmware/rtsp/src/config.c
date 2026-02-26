/*
 * ============================================================================
 * config.c — Configuration Parser (INI-style)
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"

/* ── Helpers ────────────────────────────────────────────────────────────── */

static char *trim(char *str)
{
    char *end;

    /* Trim leading whitespace */
    while (isspace((unsigned char)*str)) str++;

    if (*str == 0) return str;

    /* Trim trailing whitespace */
    end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';

    return str;
}

static int parse_bool(const char *value)
{
    if (!value) return 0;
    return (strcmp(value, "true") == 0 ||
            strcmp(value, "yes") == 0 ||
            strcmp(value, "1") == 0 ||
            strcmp(value, "on") == 0);
}

/* ── Default Configuration ──────────────────────────────────────────────── */

void config_init_defaults(rtsp_config_t *config)
{
    memset(config, 0, sizeof(*config));

    /* General */
    strncpy(config->sensor_name, "gc2053", sizeof(config->sensor_name) - 1);
    config->rtsp_port = 554;
    config->max_clients = 4;
    config->verbose = 0;

    /* Stream 0 — Main stream */
    config->stream[0].enabled = 1;
    config->stream[0].width = 1920;
    config->stream[0].height = 1080;
    config->stream[0].fps = 25;
    strncpy(config->stream[0].codec, "h264", sizeof(config->stream[0].codec) - 1);
    config->stream[0].bitrate = 2000;
    config->stream[0].gop = 50;
    config->stream[0].profile = 2;  /* High profile */
    config->stream[0].rc_mode = 0;  /* CBR */

    /* Stream 1 — Sub stream */
    config->stream[1].enabled = 1;
    config->stream[1].width = 640;
    config->stream[1].height = 360;
    config->stream[1].fps = 15;
    strncpy(config->stream[1].codec, "h264", sizeof(config->stream[1].codec) - 1);
    config->stream[1].bitrate = 512;
    config->stream[1].gop = 30;
    config->stream[1].profile = 0;  /* Baseline */
    config->stream[1].rc_mode = 0;  /* CBR */

    /* Network */
    strncpy(config->network.hostname, "t31cam", sizeof(config->network.hostname) - 1);
    config->network.dhcp = 1;

    /* System */
    config->system.ir_cut_auto = 1;
    config->system.led_enabled = 1;
    config->system.ssh_enabled = 1;
    strncpy(config->system.ssh_password, "t31cam", sizeof(config->system.ssh_password) - 1);
    config->system.osd_enabled = 0;
}

/* ── INI Parser ─────────────────────────────────────────────────────────── */

int config_load(rtsp_config_t *config, const char *filename)
{
    FILE *fp;
    char line[512];
    char current_section[64] = "";

    fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr, "[CONFIG] Cannot open '%s': %s\n", filename, strerror(errno));
        return -1;
    }

    while (fgets(line, sizeof(line), fp)) {
        char *s = trim(line);

        /* Skip empty lines and comments */
        if (*s == '\0' || *s == '#' || *s == ';')
            continue;

        /* Section header */
        if (*s == '[') {
            char *end = strchr(s, ']');
            if (end) {
                *end = '\0';
                strncpy(current_section, s + 1, sizeof(current_section) - 1);
            }
            continue;
        }

        /* Key = Value */
        char *eq = strchr(s, '=');
        if (!eq) continue;

        *eq = '\0';
        char *key = trim(s);
        char *value = trim(eq + 1);

        /* Remove quotes from value */
        size_t vlen = strlen(value);
        if (vlen >= 2 && ((value[0] == '"' && value[vlen-1] == '"') ||
                          (value[0] == '\'' && value[vlen-1] == '\''))) {
            value[vlen-1] = '\0';
            value++;
        }

        /* ── [general] section ── */
        if (strcmp(current_section, "general") == 0) {
            if (strcmp(key, "sensor") == 0)
                strncpy(config->sensor_name, value, sizeof(config->sensor_name) - 1);
            else if (strcmp(key, "rtsp_port") == 0)
                config->rtsp_port = atoi(value);
            else if (strcmp(key, "max_clients") == 0)
                config->max_clients = atoi(value);
        }
        /* ── [stream0] section ── */
        else if (strcmp(current_section, "stream0") == 0) {
            if (strcmp(key, "enabled") == 0)
                config->stream[0].enabled = parse_bool(value);
            else if (strcmp(key, "width") == 0)
                config->stream[0].width = atoi(value);
            else if (strcmp(key, "height") == 0)
                config->stream[0].height = atoi(value);
            else if (strcmp(key, "fps") == 0)
                config->stream[0].fps = atoi(value);
            else if (strcmp(key, "codec") == 0)
                strncpy(config->stream[0].codec, value, sizeof(config->stream[0].codec) - 1);
            else if (strcmp(key, "bitrate") == 0)
                config->stream[0].bitrate = atoi(value);
            else if (strcmp(key, "gop") == 0)
                config->stream[0].gop = atoi(value);
        }
        /* ── [stream1] section ── */
        else if (strcmp(current_section, "stream1") == 0) {
            if (strcmp(key, "enabled") == 0)
                config->stream[1].enabled = parse_bool(value);
            else if (strcmp(key, "width") == 0)
                config->stream[1].width = atoi(value);
            else if (strcmp(key, "height") == 0)
                config->stream[1].height = atoi(value);
            else if (strcmp(key, "fps") == 0)
                config->stream[1].fps = atoi(value);
            else if (strcmp(key, "codec") == 0)
                strncpy(config->stream[1].codec, value, sizeof(config->stream[1].codec) - 1);
            else if (strcmp(key, "bitrate") == 0)
                config->stream[1].bitrate = atoi(value);
            else if (strcmp(key, "gop") == 0)
                config->stream[1].gop = atoi(value);
        }
        /* ── [network] section ── */
        else if (strcmp(current_section, "network") == 0) {
            if (strcmp(key, "wifi_ssid") == 0)
                strncpy(config->network.wifi_ssid, value, sizeof(config->network.wifi_ssid) - 1);
            else if (strcmp(key, "wifi_password") == 0)
                strncpy(config->network.wifi_password, value, sizeof(config->network.wifi_password) - 1);
            else if (strcmp(key, "hostname") == 0)
                strncpy(config->network.hostname, value, sizeof(config->network.hostname) - 1);
            else if (strcmp(key, "dhcp") == 0)
                config->network.dhcp = parse_bool(value);
            else if (strcmp(key, "static_ip") == 0)
                strncpy(config->network.static_ip, value, sizeof(config->network.static_ip) - 1);
            else if (strcmp(key, "gateway") == 0)
                strncpy(config->network.gateway, value, sizeof(config->network.gateway) - 1);
            else if (strcmp(key, "netmask") == 0)
                strncpy(config->network.netmask, value, sizeof(config->network.netmask) - 1);
        }
        /* ── [system] section ── */
        else if (strcmp(current_section, "system") == 0) {
            if (strcmp(key, "ir_cut_auto") == 0)
                config->system.ir_cut_auto = parse_bool(value);
            else if (strcmp(key, "led_enabled") == 0)
                config->system.led_enabled = parse_bool(value);
            else if (strcmp(key, "ssh_enabled") == 0)
                config->system.ssh_enabled = parse_bool(value);
            else if (strcmp(key, "ssh_password") == 0)
                strncpy(config->system.ssh_password, value, sizeof(config->system.ssh_password) - 1);
        }
    }

    fclose(fp);
    return 0;
}

/* ── Save Configuration ─────────────────────────────────────────────────── */

int config_save(const rtsp_config_t *config, const char *filename)
{
    FILE *fp = fopen(filename, "w");
    if (!fp) {
        fprintf(stderr, "[CONFIG] Cannot write '%s': %s\n", filename, strerror(errno));
        return -1;
    }

    fprintf(fp, "# T31 RTSP Server Configuration\n");
    fprintf(fp, "# Generated automatically — edit with care\n\n");

    fprintf(fp, "[general]\n");
    fprintf(fp, "sensor=%s\n", config->sensor_name);
    fprintf(fp, "rtsp_port=%d\n", config->rtsp_port);
    fprintf(fp, "max_clients=%d\n", config->max_clients);
    fprintf(fp, "\n");

    for (int i = 0; i < MAX_STREAMS; i++) {
        fprintf(fp, "[stream%d]\n", i);
        fprintf(fp, "enabled=%s\n", config->stream[i].enabled ? "true" : "false");
        fprintf(fp, "width=%d\n", config->stream[i].width);
        fprintf(fp, "height=%d\n", config->stream[i].height);
        fprintf(fp, "fps=%d\n", config->stream[i].fps);
        fprintf(fp, "codec=%s\n", config->stream[i].codec);
        fprintf(fp, "bitrate=%d\n", config->stream[i].bitrate);
        fprintf(fp, "gop=%d\n", config->stream[i].gop);
        fprintf(fp, "\n");
    }

    fprintf(fp, "[network]\n");
    fprintf(fp, "wifi_ssid=%s\n", config->network.wifi_ssid);
    fprintf(fp, "wifi_password=%s\n", config->network.wifi_password);
    fprintf(fp, "hostname=%s\n", config->network.hostname);
    fprintf(fp, "dhcp=%s\n", config->network.dhcp ? "true" : "false");
    if (!config->network.dhcp) {
        fprintf(fp, "static_ip=%s\n", config->network.static_ip);
        fprintf(fp, "gateway=%s\n", config->network.gateway);
        fprintf(fp, "netmask=%s\n", config->network.netmask);
    }
    fprintf(fp, "\n");

    fprintf(fp, "[system]\n");
    fprintf(fp, "ir_cut_auto=%s\n", config->system.ir_cut_auto ? "true" : "false");
    fprintf(fp, "led_enabled=%s\n", config->system.led_enabled ? "true" : "false");
    fprintf(fp, "ssh_enabled=%s\n", config->system.ssh_enabled ? "true" : "false");
    fprintf(fp, "ssh_password=%s\n", config->system.ssh_password);

    fclose(fp);
    return 0;
}

/* ── Debug Dump ─────────────────────────────────────────────────────────── */

void config_dump(const rtsp_config_t *config)
{
    fprintf(stderr, "=== Configuration ===\n");
    fprintf(stderr, "Sensor: %s\n", config->sensor_name);
    fprintf(stderr, "RTSP Port: %d\n", config->rtsp_port);
    fprintf(stderr, "Max Clients: %d\n", config->max_clients);

    for (int i = 0; i < MAX_STREAMS; i++) {
        if (!config->stream[i].enabled) continue;
        fprintf(stderr, "Stream %d: %dx%d @ %d fps, %s %d kbps, GOP %d\n",
                i, config->stream[i].width, config->stream[i].height,
                config->stream[i].fps, config->stream[i].codec,
                config->stream[i].bitrate, config->stream[i].gop);
    }

    fprintf(stderr, "WiFi: %s\n", config->network.wifi_ssid);
    fprintf(stderr, "Hostname: %s\n", config->network.hostname);
    fprintf(stderr, "DHCP: %s\n", config->network.dhcp ? "yes" : "no");
    fprintf(stderr, "IR-Cut Auto: %s\n", config->system.ir_cut_auto ? "yes" : "no");
    fprintf(stderr, "SSH: %s\n", config->system.ssh_enabled ? "enabled" : "disabled");
    fprintf(stderr, "=====================\n");
}
