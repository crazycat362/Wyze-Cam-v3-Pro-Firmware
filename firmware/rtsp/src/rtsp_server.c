/*
 * ============================================================================
 * rtsp_server.c — Lightweight RTSP 1.0 Server Implementation
 * ============================================================================
 * Implements the RTSP protocol for streaming H.264/H.265 video from the
 * Ingenic T31 hardware encoder. Supports:
 *   - RTSP methods: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN
 *   - RTP over UDP and TCP (interleaved)
 *   - H.264 NAL unit packetization (FU-A fragmentation)
 *   - Multiple concurrent clients
 *   - Session management with unique IDs
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <time.h>

#include "rtsp_server.h"
#include "video_pipeline.h"

#define LOG_TAG "[RTSP]"
#define LOG(fmt, ...) fprintf(stderr, LOG_TAG " " fmt "\n", ##__VA_ARGS__)
#define LOG_ERR(fmt, ...) fprintf(stderr, LOG_TAG " ERROR: " fmt "\n", ##__VA_ARGS__)

/* ── RTP/RTSP Constants ─────────────────────────────────────────────────── */

#define RTP_PT_H264     96      /* Dynamic payload type for H.264 */
#define RTP_PT_H265     97      /* Dynamic payload type for H.265 */
#define RTP_CLOCK_RATE  90000   /* 90kHz clock for video */

/* H.264 NAL unit types */
#define H264_NAL_TYPE_MASK  0x1F
#define H264_NAL_SPS        7
#define H264_NAL_PPS        8
#define H264_NAL_IDR        5
#define H264_NAL_FUA        28  /* Fragmentation Unit type A */

/* ── Forward Declarations ───────────────────────────────────────────────── */

static void *accept_thread(void *arg);
static void *client_thread(void *arg);
static void handle_rtsp_request(rtsp_client_t *client, rtsp_server_t *server);
static void on_video_frame(const video_frame_t *frame, void *userdata);

/* ── Helper Functions ───────────────────────────────────────────────────── */

static uint32_t generate_ssrc(void)
{
    srand(time(NULL) ^ getpid());
    return (uint32_t)rand();
}

static void generate_session_id(char *buf, size_t size)
{
    snprintf(buf, size, "%08X%08X",
             (uint32_t)rand(), (uint32_t)time(NULL));
}

static uint64_t get_ntp_timestamp(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * RTP_CLOCK_RATE +
           (uint64_t)tv.tv_usec * RTP_CLOCK_RATE / 1000000;
}

static int set_socket_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* ── RTP Packet Building ────────────────────────────────────────────────── */

/*
 * RTP Header (RFC 3550):
 *  0                   1                   2                   3
 *  0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
 * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 * |V=2|P|X|  CC   |M|     PT      |       Sequence Number         |
 * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 * |                           Timestamp                           |
 * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 * |                     SSRC                                      |
 * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 */

static void build_rtp_header(uint8_t *buf, int marker, int pt,
                              uint16_t seq, uint32_t timestamp, uint32_t ssrc)
{
    buf[0] = 0x80;                          /* V=2, P=0, X=0, CC=0 */
    buf[1] = (marker ? 0x80 : 0x00) | pt;  /* M bit + payload type */
    buf[2] = (seq >> 8) & 0xFF;
    buf[3] = seq & 0xFF;
    buf[4] = (timestamp >> 24) & 0xFF;
    buf[5] = (timestamp >> 16) & 0xFF;
    buf[6] = (timestamp >> 8) & 0xFF;
    buf[7] = timestamp & 0xFF;
    buf[8] = (ssrc >> 24) & 0xFF;
    buf[9] = (ssrc >> 16) & 0xFF;
    buf[10] = (ssrc >> 8) & 0xFF;
    buf[11] = ssrc & 0xFF;
}

/* ── H.264 RTP Packetization (RFC 6184) ─────────────────────────────────── */

/*
 * Small NAL units (≤ MTU) are sent as single NAL unit packets.
 * Large NAL units (> MTU) are fragmented using FU-A (type 28):
 *
 * FU-A indicator: [F|NRI|Type=28]
 * FU-A header:    [S|E|R|Type]
 *   S = Start bit (first fragment)
 *   E = End bit (last fragment)
 *   R = Reserved
 *   Type = NAL unit type from original NAL header
 */

static int send_rtp_h264(rtsp_client_t *client, const uint8_t *nal_data,
                          uint32_t nal_size, uint32_t timestamp, int is_last)
{
    uint8_t packet[RTP_HEADER_SIZE + RTP_MAX_PAYLOAD + 2];
    rtp_session_t *rtp = &client->rtp;

    if (nal_size == 0) return 0;

    if (nal_size <= RTP_MAX_PAYLOAD) {
        /* Single NAL unit packet — fits in one RTP packet */
        build_rtp_header(packet, is_last ? 1 : 0, RTP_PT_H264,
                         rtp->rtp_seq++, timestamp, rtp->ssrc);
        memcpy(packet + RTP_HEADER_SIZE, nal_data, nal_size);

        int total_size = RTP_HEADER_SIZE + nal_size;

        if (client->transport == TRANSPORT_UDP) {
            sendto(rtp->rtp_socket, packet, total_size, 0,
                   (struct sockaddr *)&rtp->rtp_addr, sizeof(rtp->rtp_addr));
        } else {
            /* TCP interleaved: $ + channel + length + data */
            uint8_t header[4];
            header[0] = '$';
            header[1] = rtp->tcp_rtp_channel;
            header[2] = (total_size >> 8) & 0xFF;
            header[3] = total_size & 0xFF;
            send(client->socket, header, 4, MSG_NOSIGNAL);
            send(client->socket, packet, total_size, MSG_NOSIGNAL);
        }
    } else {
        /* FU-A fragmentation — split large NAL into multiple RTP packets */
        uint8_t nal_header = nal_data[0];
        uint8_t nal_type = nal_header & H264_NAL_TYPE_MASK;
        uint8_t nri = nal_header & 0x60;

        const uint8_t *payload = nal_data + 1;
        uint32_t remaining = nal_size - 1;
        int is_first = 1;

        while (remaining > 0) {
            uint32_t frag_size = remaining > (RTP_MAX_PAYLOAD - 2) ?
                                 (RTP_MAX_PAYLOAD - 2) : remaining;
            int is_end = (frag_size == remaining);

            build_rtp_header(packet,
                             (is_end && is_last) ? 1 : 0,
                             RTP_PT_H264,
                             rtp->rtp_seq++, timestamp, rtp->ssrc);

            /* FU-A indicator */
            packet[RTP_HEADER_SIZE] = nri | H264_NAL_FUA;

            /* FU-A header */
            packet[RTP_HEADER_SIZE + 1] = nal_type;
            if (is_first) packet[RTP_HEADER_SIZE + 1] |= 0x80;  /* S bit */
            if (is_end)   packet[RTP_HEADER_SIZE + 1] |= 0x40;  /* E bit */

            memcpy(packet + RTP_HEADER_SIZE + 2, payload, frag_size);

            int total_size = RTP_HEADER_SIZE + 2 + frag_size;

            if (client->transport == TRANSPORT_UDP) {
                sendto(rtp->rtp_socket, packet, total_size, 0,
                       (struct sockaddr *)&rtp->rtp_addr, sizeof(rtp->rtp_addr));
            } else {
                uint8_t header[4];
                header[0] = '$';
                header[1] = rtp->tcp_rtp_channel;
                header[2] = (total_size >> 8) & 0xFF;
                header[3] = total_size & 0xFF;
                send(client->socket, header, 4, MSG_NOSIGNAL);
                send(client->socket, packet, total_size, MSG_NOSIGNAL);
            }

            payload += frag_size;
            remaining -= frag_size;
            is_first = 0;
        }
    }

    client->frames_sent++;
    client->bytes_sent += nal_size;

    return 0;
}

/* ── NAL Unit Extraction ────────────────────────────────────────────────── */

/*
 * Find NAL units in an H.264 bitstream.
 * NAL units are delimited by start codes: 0x000001 or 0x00000001
 */
static int find_nal_units(const uint8_t *data, uint32_t size,
                           const uint8_t **nals, uint32_t *nal_sizes,
                           int max_nals)
{
    int count = 0;
    uint32_t i = 0;

    while (i < size - 3 && count < max_nals) {
        /* Look for start code */
        if (data[i] == 0x00 && data[i+1] == 0x00) {
            uint32_t start;
            if (data[i+2] == 0x01) {
                start = i + 3;
            } else if (i < size - 4 && data[i+2] == 0x00 && data[i+3] == 0x01) {
                start = i + 4;
            } else {
                i++;
                continue;
            }

            /* Find end of this NAL (next start code or end of data) */
            uint32_t end = size;
            for (uint32_t j = start; j < size - 3; j++) {
                if (data[j] == 0x00 && data[j+1] == 0x00 &&
                    (data[j+2] == 0x01 || (j < size - 4 && data[j+2] == 0x00 && data[j+3] == 0x01))) {
                    end = j;
                    break;
                }
            }

            nals[count] = data + start;
            nal_sizes[count] = end - start;
            count++;

            i = end;
        } else {
            i++;
        }
    }

    return count;
}

/* ── Video Frame Callback ───────────────────────────────────────────────── */

static void on_video_frame(const video_frame_t *frame, void *userdata)
{
    rtsp_server_t *server = (rtsp_server_t *)userdata;

    pthread_mutex_lock(&server->clients_lock);

    for (int i = 0; i < RTSP_MAX_CLIENTS; i++) {
        rtsp_client_t *client = &server->clients[i];

        /* Only send to playing clients on the matching channel */
        if (!client->active || client->state != CLIENT_STATE_PLAYING ||
            client->stream_channel != frame->channel) {
            continue;
        }

        /* Wait for first keyframe before sending to client */
        if (!client->got_keyframe) {
            if (frame->type == FRAME_TYPE_I) {
                client->got_keyframe = 1;
                LOG("Client %s: Got first keyframe on channel %d",
                    inet_ntoa(client->addr.sin_addr), frame->channel);
            } else {
                continue;  /* Skip until we get a keyframe */
            }
        }

        /* Extract and send NAL units */
        const uint8_t *nals[32];
        uint32_t nal_sizes[32];
        int nal_count = find_nal_units(frame->data, frame->size,
                                        nals, nal_sizes, 32);

        uint32_t rtp_ts = (uint32_t)(frame->timestamp * RTP_CLOCK_RATE / 1000000);

        for (int n = 0; n < nal_count; n++) {
            send_rtp_h264(client, nals[n], nal_sizes[n],
                          rtp_ts, (n == nal_count - 1));
        }
    }

    pthread_mutex_unlock(&server->clients_lock);

    server->stats.total_frames++;
    server->stats.total_bytes += frame->size;
}

/* ── RTSP Protocol Handler ──────────────────────────────────────────────── */

static void send_response(rtsp_client_t *client, int status_code,
                           const char *status_text, int cseq,
                           const char *extra_headers, const char *body)
{
    char response[4096];
    int len;

    if (body && body[0]) {
        len = snprintf(response, sizeof(response),
                       "RTSP/1.0 %d %s\r\n"
                       "CSeq: %d\r\n"
                       "%s"
                       "Content-Length: %d\r\n"
                       "\r\n"
                       "%s",
                       status_code, status_text, cseq,
                       extra_headers ? extra_headers : "",
                       (int)strlen(body), body);
    } else {
        len = snprintf(response, sizeof(response),
                       "RTSP/1.0 %d %s\r\n"
                       "CSeq: %d\r\n"
                       "%s"
                       "\r\n",
                       status_code, status_text, cseq,
                       extra_headers ? extra_headers : "");
    }

    send(client->socket, response, len, MSG_NOSIGNAL);
}

static void handle_options(rtsp_client_t *client, int cseq)
{
    send_response(client, 200, "OK", cseq,
                  "Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN\r\n",
                  NULL);
}

static void handle_describe(rtsp_client_t *client, rtsp_server_t *server,
                             int cseq, const char *url)
{
    /* Determine which stream was requested */
    int channel = 0;
    if (strstr(url, "stream1") || strstr(url, "ch1")) {
        channel = 1;
    }
    client->stream_channel = channel;

    const stream_config_t *sc = &server->config->stream[channel];

    /* Generate SDP (Session Description Protocol) */
    char sdp[2048];
    char local_ip[INET_ADDRSTRLEN] = "0.0.0.0";

    /* Get our local IP from the socket */
    struct sockaddr_in local_addr;
    socklen_t addr_len = sizeof(local_addr);
    if (getsockname(client->socket, (struct sockaddr *)&local_addr, &addr_len) == 0) {
        inet_ntop(AF_INET, &local_addr.sin_addr, local_ip, sizeof(local_ip));
    }

    int payload_type = (strcmp(sc->codec, "h265") == 0) ? RTP_PT_H265 : RTP_PT_H264;
    const char *codec_name = (strcmp(sc->codec, "h265") == 0) ? "H265" : "H264";

    snprintf(sdp, sizeof(sdp),
             "v=0\r\n"
             "o=- %lu 1 IN IP4 %s\r\n"
             "s=T31 RTSP Stream %d\r\n"
             "t=0 0\r\n"
             "a=tool:T31-RTSP-Server/1.0\r\n"
             "a=type:broadcast\r\n"
             "a=control:*\r\n"
             "m=video 0 RTP/AVP %d\r\n"
             "c=IN IP4 0.0.0.0\r\n"
             "a=rtpmap:%d %s/%d\r\n"
             "a=fmtp:%d packetization-mode=1\r\n"
             "a=framerate:%d\r\n"
             "a=control:track0\r\n",
             (unsigned long)time(NULL), local_ip, channel,
             payload_type,
             payload_type, codec_name, RTP_CLOCK_RATE,
             payload_type,
             sc->fps);

    send_response(client, 200, "OK", cseq,
                  "Content-Type: application/sdp\r\n",
                  sdp);
}

static void handle_setup(rtsp_client_t *client, rtsp_server_t *server,
                          int cseq, const char *transport_header)
{
    rtp_session_t *rtp = &client->rtp;

    /* Generate session ID */
    generate_session_id(client->session_id, sizeof(client->session_id));

    /* Parse transport header */
    if (strstr(transport_header, "TCP")) {
        /* TCP interleaved mode */
        client->transport = TRANSPORT_TCP_INTERLEAVED;
        rtp->tcp_rtp_channel = 0;
        rtp->tcp_rtcp_channel = 1;

        /* Parse interleaved channels if specified */
        const char *interleaved = strstr(transport_header, "interleaved=");
        if (interleaved) {
            sscanf(interleaved, "interleaved=%d-%d",
                   &rtp->tcp_rtp_channel, &rtp->tcp_rtcp_channel);
        }

        rtp->ssrc = generate_ssrc();
        rtp->rtp_seq = 0;

        char headers[512];
        snprintf(headers, sizeof(headers),
                 "Transport: RTP/AVP/TCP;unicast;interleaved=%d-%d\r\n"
                 "Session: %s\r\n",
                 rtp->tcp_rtp_channel, rtp->tcp_rtcp_channel,
                 client->session_id);

        send_response(client, 200, "OK", cseq, headers, NULL);

    } else {
        /* UDP mode */
        client->transport = TRANSPORT_UDP;

        /* Parse client RTP/RTCP ports */
        int client_rtp_port = 0, client_rtcp_port = 0;
        const char *port_str = strstr(transport_header, "client_port=");
        if (port_str) {
            sscanf(port_str, "client_port=%d-%d",
                   &client_rtp_port, &client_rtcp_port);
        }

        /* Create UDP sockets for RTP and RTCP */
        rtp->rtp_socket = socket(AF_INET, SOCK_DGRAM, 0);
        rtp->rtcp_socket = socket(AF_INET, SOCK_DGRAM, 0);

        /* Bind to ephemeral ports */
        struct sockaddr_in bind_addr;
        memset(&bind_addr, 0, sizeof(bind_addr));
        bind_addr.sin_family = AF_INET;
        bind_addr.sin_addr.s_addr = INADDR_ANY;
        bind_addr.sin_port = 0;

        bind(rtp->rtp_socket, (struct sockaddr *)&bind_addr, sizeof(bind_addr));
        bind(rtp->rtcp_socket, (struct sockaddr *)&bind_addr, sizeof(bind_addr));

        /* Get our assigned ports */
        socklen_t addr_len = sizeof(bind_addr);
        getsockname(rtp->rtp_socket, (struct sockaddr *)&bind_addr, &addr_len);
        int server_rtp_port = ntohs(bind_addr.sin_port);

        getsockname(rtp->rtcp_socket, (struct sockaddr *)&bind_addr, &addr_len);
        int server_rtcp_port = ntohs(bind_addr.sin_port);

        /* Set client destination addresses */
        rtp->rtp_addr.sin_family = AF_INET;
        rtp->rtp_addr.sin_addr = client->addr.sin_addr;
        rtp->rtp_addr.sin_port = htons(client_rtp_port);

        rtp->rtcp_addr.sin_family = AF_INET;
        rtp->rtcp_addr.sin_addr = client->addr.sin_addr;
        rtp->rtcp_addr.sin_port = htons(client_rtcp_port);

        rtp->ssrc = generate_ssrc();
        rtp->rtp_seq = 0;

        char headers[512];
        snprintf(headers, sizeof(headers),
                 "Transport: RTP/AVP;unicast;client_port=%d-%d;"
                 "server_port=%d-%d;ssrc=%08X\r\n"
                 "Session: %s\r\n",
                 client_rtp_port, client_rtcp_port,
                 server_rtp_port, server_rtcp_port,
                 rtp->ssrc, client->session_id);

        send_response(client, 200, "OK", cseq, headers, NULL);
    }

    client->state = CLIENT_STATE_SETUP;
    LOG("Client %s: SETUP stream%d (%s)",
        inet_ntoa(client->addr.sin_addr),
        client->stream_channel,
        client->transport == TRANSPORT_UDP ? "UDP" : "TCP");
}

static void handle_play(rtsp_client_t *client, rtsp_server_t *server, int cseq)
{
    client->state = CLIENT_STATE_PLAYING;
    client->got_keyframe = 0;

    /* Request an IDR so client can start decoding immediately */
    video_pipeline_request_idr(server->pipeline, client->stream_channel);

    char headers[256];
    snprintf(headers, sizeof(headers),
             "Session: %s\r\n"
             "Range: npt=0.000-\r\n",
             client->session_id);

    send_response(client, 200, "OK", cseq, headers, NULL);

    LOG("Client %s: PLAY stream%d",
        inet_ntoa(client->addr.sin_addr), client->stream_channel);
}

static void handle_teardown(rtsp_client_t *client, int cseq)
{
    char headers[128];
    snprintf(headers, sizeof(headers),
             "Session: %s\r\n", client->session_id);

    send_response(client, 200, "OK", cseq, headers, NULL);

    client->state = CLIENT_STATE_TEARDOWN;
    LOG("Client %s: TEARDOWN", inet_ntoa(client->addr.sin_addr));
}

/* ── RTSP Request Parser ───────────────────────────────────────────────── */

static void handle_rtsp_request(rtsp_client_t *client, rtsp_server_t *server)
{
    char *buf = client->recv_buf;
    char method[32] = "";
    char url[256] = "";
    int cseq = 0;
    char transport[256] = "";

    /* Parse request line */
    sscanf(buf, "%31s %255s", method, url);

    /* Parse CSeq */
    char *cseq_line = strstr(buf, "CSeq:");
    if (cseq_line) {
        sscanf(cseq_line, "CSeq: %d", &cseq);
    }

    /* Parse Transport header */
    char *transport_line = strstr(buf, "Transport:");
    if (transport_line) {
        char *eol = strstr(transport_line, "\r\n");
        if (eol) {
            int len = eol - transport_line;
            if (len < (int)sizeof(transport)) {
                strncpy(transport, transport_line + 10, len - 10);
            }
        }
    }

    /* Dispatch based on method */
    if (strcmp(method, "OPTIONS") == 0) {
        handle_options(client, cseq);
    } else if (strcmp(method, "DESCRIBE") == 0) {
        handle_describe(client, server, cseq, url);
    } else if (strcmp(method, "SETUP") == 0) {
        handle_setup(client, server, cseq, transport);
    } else if (strcmp(method, "PLAY") == 0) {
        handle_play(client, server, cseq);
    } else if (strcmp(method, "TEARDOWN") == 0) {
        handle_teardown(client, cseq);
    } else {
        send_response(client, 405, "Method Not Allowed", cseq, NULL, NULL);
        LOG("Client %s: Unknown method '%s'",
            inet_ntoa(client->addr.sin_addr), method);
    }
}

/* ── Client Thread ──────────────────────────────────────────────────────── */

static void *client_thread(void *arg)
{
    struct { rtsp_server_t *server; int index; } *ctx = arg;
    rtsp_server_t *server = ctx->server;
    int idx = ctx->index;
    free(ctx);

    rtsp_client_t *client = &server->clients[idx];

    LOG("Client connected: %s:%d",
        inet_ntoa(client->addr.sin_addr), ntohs(client->addr.sin_port));

    /* Set socket timeout */
    struct timeval tv;
    tv.tv_sec = 60;
    tv.tv_usec = 0;
    setsockopt(client->socket, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    /* Disable Nagle's algorithm for low latency */
    int flag = 1;
    setsockopt(client->socket, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

    /* Client request loop */
    while (client->active && server->running) {
        /* Read RTSP request */
        int bytes = recv(client->socket, client->recv_buf + client->recv_len,
                         RTSP_BUFFER_SIZE - client->recv_len - 1, 0);

        if (bytes <= 0) {
            if (bytes == 0) {
                LOG("Client %s: Disconnected",
                    inet_ntoa(client->addr.sin_addr));
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                LOG("Client %s: Recv error: %s",
                    inet_ntoa(client->addr.sin_addr), strerror(errno));
            }
            break;
        }

        client->recv_len += bytes;
        client->recv_buf[client->recv_len] = '\0';

        /* Check for complete RTSP request (ends with \r\n\r\n) */
        while (strstr(client->recv_buf, "\r\n\r\n")) {
            handle_rtsp_request(client, server);

            /* Check if client wants to disconnect */
            if (client->state == CLIENT_STATE_TEARDOWN) {
                goto disconnect;
            }

            /* Remove processed request from buffer */
            char *end = strstr(client->recv_buf, "\r\n\r\n") + 4;
            int remaining = client->recv_len - (end - client->recv_buf);
            if (remaining > 0) {
                memmove(client->recv_buf, end, remaining);
            }
            client->recv_len = remaining;
            client->recv_buf[client->recv_len] = '\0';
        }
    }

disconnect:
    LOG("Client %s: Closing (frames=%lu, bytes=%lu)",
        inet_ntoa(client->addr.sin_addr),
        (unsigned long)client->frames_sent,
        (unsigned long)client->bytes_sent);

    /* Cleanup */
    pthread_mutex_lock(&server->clients_lock);

    close(client->socket);
    if (client->rtp.rtp_socket > 0)  close(client->rtp.rtp_socket);
    if (client->rtp.rtcp_socket > 0) close(client->rtp.rtcp_socket);

    client->active = 0;
    client->state = CLIENT_STATE_IDLE;
    server->stats.active_clients--;

    pthread_mutex_unlock(&server->clients_lock);

    return NULL;
}

/* ── Accept Thread ──────────────────────────────────────────────────────── */

static void *accept_thread(void *arg)
{
    rtsp_server_t *server = (rtsp_server_t *)arg;

    LOG("Accept thread started, listening on port %d", server->port);

    while (server->running) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int client_fd = accept(server->listen_socket,
                                (struct sockaddr *)&client_addr, &addr_len);

        if (client_fd < 0) {
            if (server->running) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    LOG_ERR("Accept failed: %s", strerror(errno));
                }
            }
            continue;
        }

        /* Find a free client slot */
        pthread_mutex_lock(&server->clients_lock);

        int slot = -1;
        for (int i = 0; i < RTSP_MAX_CLIENTS; i++) {
            if (!server->clients[i].active) {
                slot = i;
                break;
            }
        }

        if (slot < 0 || server->stats.active_clients >= server->max_clients) {
            pthread_mutex_unlock(&server->clients_lock);
            LOG_ERR("Max clients reached, rejecting %s",
                    inet_ntoa(client_addr.sin_addr));
            close(client_fd);
            continue;
        }

        /* Initialize client */
        rtsp_client_t *client = &server->clients[slot];
        memset(client, 0, sizeof(*client));
        client->socket = client_fd;
        client->addr = client_addr;
        client->state = CLIENT_STATE_IDLE;
        client->active = 1;

        server->stats.active_clients++;
        server->stats.total_connections++;

        /* Start client thread */
        struct { rtsp_server_t *server; int index; } *ctx;
        ctx = malloc(sizeof(*ctx));
        ctx->server = server;
        ctx->index = slot;

        pthread_create(&client->thread, NULL, client_thread, ctx);
        pthread_detach(client->thread);

        pthread_mutex_unlock(&server->clients_lock);
    }

    LOG("Accept thread stopped");
    return NULL;
}

/* ── Public API ─────────────────────────────────────────────────────────── */

int rtsp_server_init(rtsp_server_t *server, const rtsp_config_t *config,
                     video_pipeline_t *pipeline)
{
    memset(server, 0, sizeof(*server));
    server->config = config;
    server->pipeline = pipeline;
    server->port = config->rtsp_port;
    server->max_clients = config->max_clients;
    pthread_mutex_init(&server->clients_lock, NULL);

    /* Register frame callback with the video pipeline */
    video_pipeline_set_callback(pipeline, on_video_frame, server);

    /* Create TCP listening socket */
    server->listen_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server->listen_socket < 0) {
        LOG_ERR("Failed to create socket: %s", strerror(errno));
        return -1;
    }

    /* Allow address reuse */
    int opt = 1;
    setsockopt(server->listen_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* Bind to RTSP port */
    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = INADDR_ANY;
    bind_addr.sin_port = htons(server->port);

    if (bind(server->listen_socket, (struct sockaddr *)&bind_addr,
             sizeof(bind_addr)) < 0) {
        LOG_ERR("Failed to bind to port %d: %s", server->port, strerror(errno));
        close(server->listen_socket);
        return -1;
    }

    if (listen(server->listen_socket, 5) < 0) {
        LOG_ERR("Failed to listen: %s", strerror(errno));
        close(server->listen_socket);
        return -1;
    }

    LOG("RTSP server initialized on port %d (max %d clients)",
        server->port, server->max_clients);

    return 0;
}

int rtsp_server_start(rtsp_server_t *server)
{
    server->running = 1;

    int ret = pthread_create(&server->accept_thread, NULL, accept_thread, server);
    if (ret != 0) {
        LOG_ERR("Failed to create accept thread: %s", strerror(ret));
        return -1;
    }

    LOG("RTSP server started");
    return 0;
}

void rtsp_server_stop(rtsp_server_t *server)
{
    server->running = 0;

    /* Close listening socket to unblock accept() */
    if (server->listen_socket > 0) {
        shutdown(server->listen_socket, SHUT_RDWR);
        close(server->listen_socket);
        server->listen_socket = -1;
    }

    /* Wait for accept thread */
    pthread_join(server->accept_thread, NULL);

    /* Disconnect all clients */
    pthread_mutex_lock(&server->clients_lock);
    for (int i = 0; i < RTSP_MAX_CLIENTS; i++) {
        if (server->clients[i].active) {
            server->clients[i].active = 0;
            close(server->clients[i].socket);
        }
    }
    pthread_mutex_unlock(&server->clients_lock);

    LOG("RTSP server stopped");
}

void rtsp_server_destroy(rtsp_server_t *server)
{
    pthread_mutex_destroy(&server->clients_lock);
    LOG("RTSP server destroyed");
}

void rtsp_server_get_stats(const rtsp_server_t *server, rtsp_server_stats_t *stats)
{
    if (stats) {
        *stats = server->stats;
    }
}
