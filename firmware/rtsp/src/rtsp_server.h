/*
 * ============================================================================
 * rtsp_server.h — Lightweight RTSP 1.0 Server
 * ============================================================================
 */

#ifndef RTSP_SERVER_H
#define RTSP_SERVER_H

#include <stdint.h>
#include <pthread.h>
#include <netinet/in.h>
#include "config.h"
#include "video_pipeline.h"

/* Maximum concurrent RTSP clients */
#define RTSP_MAX_CLIENTS    8
#define RTSP_BUFFER_SIZE    4096
#define RTP_MAX_PAYLOAD     1400    /* MTU-safe RTP payload size */
#define RTP_HEADER_SIZE     12

/* RTSP session states */
typedef enum {
    CLIENT_STATE_IDLE = 0,
    CLIENT_STATE_OPTIONS,
    CLIENT_STATE_DESCRIBE,
    CLIENT_STATE_SETUP,
    CLIENT_STATE_PLAYING,
    CLIENT_STATE_TEARDOWN,
} client_state_t;

/* Transport mode */
typedef enum {
    TRANSPORT_UDP = 0,
    TRANSPORT_TCP_INTERLEAVED,
} transport_mode_t;

/* RTP session for a client */
typedef struct {
    int             rtp_socket;
    int             rtcp_socket;
    struct sockaddr_in rtp_addr;
    struct sockaddr_in rtcp_addr;
    uint16_t        rtp_seq;
    uint32_t        rtp_timestamp;
    uint32_t        ssrc;
    int             channel;        /* Video channel (0 or 1) */

    /* TCP interleaved */
    int             tcp_rtp_channel;
    int             tcp_rtcp_channel;
} rtp_session_t;

/* RTSP client connection */
typedef struct {
    int             socket;
    struct sockaddr_in addr;
    client_state_t  state;
    transport_mode_t transport;
    char            session_id[32];
    int             stream_channel;  /* 0=main, 1=sub */

    rtp_session_t   rtp;

    /* Receive buffer */
    char            recv_buf[RTSP_BUFFER_SIZE];
    int             recv_len;

    /* Client thread */
    pthread_t       thread;
    int             active;

    /* Statistics */
    uint64_t        frames_sent;
    uint64_t        bytes_sent;
    int             got_keyframe;   /* Has received at least one keyframe */
} rtsp_client_t;

/* Server statistics */
typedef struct {
    int             active_clients;
    uint64_t        total_frames;
    uint64_t        total_bytes;
    uint64_t        total_connections;
} rtsp_server_stats_t;

/* RTSP server context */
typedef struct {
    int             listen_socket;
    int             port;
    int             max_clients;
    int             running;

    /* Client tracking */
    rtsp_client_t   clients[RTSP_MAX_CLIENTS];
    pthread_mutex_t clients_lock;

    /* Video pipeline reference */
    video_pipeline_t *pipeline;
    const rtsp_config_t *config;

    /* Accept thread */
    pthread_t       accept_thread;

    /* Statistics */
    rtsp_server_stats_t stats;
} rtsp_server_t;

/* ── API ── */

/**
 * Initialize the RTSP server.
 * Returns 0 on success, negative on error.
 */
int rtsp_server_init(rtsp_server_t *server, const rtsp_config_t *config,
                     video_pipeline_t *pipeline);

/**
 * Start accepting RTSP connections.
 * Returns 0 on success, negative on error.
 */
int rtsp_server_start(rtsp_server_t *server);

/**
 * Stop the RTSP server and disconnect all clients.
 */
void rtsp_server_stop(rtsp_server_t *server);

/**
 * Destroy the RTSP server and free resources.
 */
void rtsp_server_destroy(rtsp_server_t *server);

/**
 * Get server statistics.
 */
void rtsp_server_get_stats(const rtsp_server_t *server, rtsp_server_stats_t *stats);

#endif /* RTSP_SERVER_H */
