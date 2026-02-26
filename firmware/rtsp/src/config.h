/*
 * ============================================================================
 * config.h — RTSP Server Configuration
 * ============================================================================
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>

#define MAX_STREAMS     2
#define MAX_CLIENTS     8
#define MAX_NAME_LEN    64
#define MAX_PATH_LEN    256

/* Stream configuration */
typedef struct {
    int     enabled;
    int     width;
    int     height;
    int     fps;
    char    codec[16];      /* "h264" or "h265" */
    int     bitrate;        /* kbps */
    int     gop;            /* keyframe interval (frames) */
    int     profile;        /* 0=baseline, 1=main, 2=high */
    int     rc_mode;        /* 0=CBR, 1=VBR, 2=FIXQP */
} stream_config_t;

/* Network configuration */
typedef struct {
    char    wifi_ssid[64];
    char    wifi_password[64];
    char    hostname[32];
    int     dhcp;
    char    static_ip[16];
    char    gateway[16];
    char    netmask[16];
    char    dns[16];
} network_config_t;

/* System configuration */
typedef struct {
    int     ir_cut_auto;
    int     led_enabled;
    int     ssh_enabled;
    char    ssh_password[64];
    int     osd_enabled;        /* On-Screen Display */
    char    osd_text[128];      /* OSD text overlay */
} system_config_t;

/* Main configuration structure */
typedef struct {
    /* General */
    char    sensor_name[MAX_NAME_LEN];  /* e.g., "gc2053", "sc2336" */
    int     rtsp_port;
    int     max_clients;
    int     verbose;

    /* Streams */
    stream_config_t stream[MAX_STREAMS];

    /* Network */
    network_config_t network;

    /* System */
    system_config_t system;
} rtsp_config_t;

/* ── API ── */

/**
 * Initialize config with sane defaults
 */
void config_init_defaults(rtsp_config_t *config);

/**
 * Load configuration from an INI-style file
 * Returns 0 on success, -1 on error
 */
int config_load(rtsp_config_t *config, const char *filename);

/**
 * Save current configuration to file
 * Returns 0 on success, -1 on error
 */
int config_save(const rtsp_config_t *config, const char *filename);

/**
 * Print configuration to stderr (for debugging)
 */
void config_dump(const rtsp_config_t *config);

#endif /* CONFIG_H */
