/*
 * ============================================================================
 * encoder.h — T31 Hardware Encoder Wrapper
 * ============================================================================
 */

#ifndef ENCODER_H
#define ENCODER_H

#include <stdint.h>

/* Encoder codec types */
typedef enum {
    ENC_CODEC_H264 = 0,
    ENC_CODEC_H265 = 1,
} enc_codec_t;

/* Rate control modes */
typedef enum {
    ENC_RC_CBR = 0,     /* Constant Bitrate */
    ENC_RC_VBR = 1,     /* Variable Bitrate */
    ENC_RC_FIXQP = 2,   /* Fixed QP */
} enc_rc_mode_t;

/* H.264 Profile */
typedef enum {
    ENC_PROFILE_BASELINE = 66,
    ENC_PROFILE_MAIN = 77,
    ENC_PROFILE_HIGH = 100,
} enc_profile_t;

/* Encoder channel parameters */
typedef struct {
    enc_codec_t     codec;
    int             width;
    int             height;
    int             fps;
    int             bitrate;        /* kbps */
    int             gop;            /* GOP size (keyframe interval) */
    enc_rc_mode_t   rc_mode;
    enc_profile_t   profile;
    int             max_qp;
    int             min_qp;
} enc_params_t;

/* Encoder statistics */
typedef struct {
    uint64_t    encoded_frames;
    uint64_t    encoded_bytes;
    uint64_t    keyframes;
    uint32_t    avg_bitrate;    /* Current average bitrate in kbps */
    uint32_t    avg_qp;         /* Current average QP */
    double      avg_fps;        /* Current average FPS */
} enc_stats_t;

/* ── API ── */

/**
 * Initialize encoder with default parameters for the given codec.
 */
void encoder_params_default(enc_params_t *params, enc_codec_t codec);

/**
 * Set new encoder parameters on a running channel.
 * Returns 0 on success.
 */
int encoder_set_params(int channel, const enc_params_t *params);

/**
 * Get current encoder parameters.
 */
int encoder_get_params(int channel, enc_params_t *params);

/**
 * Set bitrate dynamically (kbps).
 */
int encoder_set_bitrate(int channel, int bitrate_kbps);

/**
 * Set GOP (keyframe interval) dynamically.
 */
int encoder_set_gop(int channel, int gop);

/**
 * Set framerate dynamically.
 */
int encoder_set_fps(int channel, int fps);

/**
 * Request an immediate IDR/keyframe.
 */
int encoder_request_idr(int channel);

/**
 * Get encoder statistics.
 */
int encoder_get_stats(int channel, enc_stats_t *stats);

#endif /* ENCODER_H */
