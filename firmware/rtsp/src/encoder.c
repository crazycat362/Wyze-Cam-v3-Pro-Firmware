/*
 * ============================================================================
 * encoder.c — T31 Hardware Encoder Wrapper Implementation
 * ============================================================================
 * Provides a simplified interface to the T31's hardware H.264/H.265 encoder
 * through the IMP SDK. Allows runtime parameter changes (bitrate, FPS, GOP).
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include "encoder.h"

#define LOG_TAG "[ENC]"
#define LOG(fmt, ...) fprintf(stderr, LOG_TAG " " fmt "\n", ##__VA_ARGS__)
#define LOG_ERR(fmt, ...) fprintf(stderr, LOG_TAG " ERROR: " fmt "\n", ##__VA_ARGS__)

/* IMP library handle (shared with video_pipeline.c) */
extern void *g_imp_handle;

/* ── Default Parameters ─────────────────────────────────────────────────── */

void encoder_params_default(enc_params_t *params, enc_codec_t codec)
{
    memset(params, 0, sizeof(*params));
    params->codec = codec;
    params->width = 1920;
    params->height = 1080;
    params->fps = 25;
    params->bitrate = 2000;
    params->gop = 50;
    params->rc_mode = ENC_RC_CBR;
    params->max_qp = 45;
    params->min_qp = 15;

    if (codec == ENC_CODEC_H264) {
        params->profile = ENC_PROFILE_HIGH;
    } else {
        params->profile = ENC_PROFILE_MAIN;
    }
}

/* ── Dynamic IMP Calls ──────────────────────────────────────────────────── */

/*
 * These functions call into the IMP SDK via dynamically loaded symbols.
 * On the actual device, libimp.so provides:
 *   IMP_Encoder_SetChnAttr()
 *   IMP_Encoder_GetChnAttr()
 *   IMP_Encoder_SetChnBitRate()
 *   IMP_Encoder_SetChnFPS()
 *   IMP_Encoder_SetChnGopLen()
 *   IMP_Encoder_RequestIDR()
 */

int encoder_set_params(int channel, const enc_params_t *params)
{
    if (!g_imp_handle) {
        LOG_ERR("IMP library not loaded");
        return -1;
    }

    /* Set bitrate */
    typedef int (*set_bitrate_t)(int chn, int bitrate);
    set_bitrate_t set_br = dlsym(g_imp_handle, "IMP_Encoder_SetChnBitRate");
    if (set_br) {
        int ret = set_br(channel, params->bitrate);
        if (ret < 0) LOG_ERR("SetBitRate(%d, %d) failed: %d", channel, params->bitrate, ret);
    }

    /* Set FPS */
    typedef int (*set_fps_t)(int chn, int fps_num, int fps_den);
    set_fps_t set_fps_fn = dlsym(g_imp_handle, "IMP_Encoder_SetChnFPS");
    if (set_fps_fn) {
        int ret = set_fps_fn(channel, params->fps, 1);
        if (ret < 0) LOG_ERR("SetFPS(%d, %d) failed: %d", channel, params->fps, ret);
    }

    /* Set GOP */
    typedef int (*set_gop_t)(int chn, int gop);
    set_gop_t set_gop_fn = dlsym(g_imp_handle, "IMP_Encoder_SetChnGopLen");
    if (set_gop_fn) {
        int ret = set_gop_fn(channel, params->gop);
        if (ret < 0) LOG_ERR("SetGOP(%d, %d) failed: %d", channel, params->gop, ret);
    }

    LOG("Channel %d params updated: %s %dx%d @ %d fps, %d kbps, GOP=%d",
        channel,
        params->codec == ENC_CODEC_H264 ? "H.264" : "H.265",
        params->width, params->height,
        params->fps, params->bitrate, params->gop);

    return 0;
}

int encoder_get_params(int channel, enc_params_t *params)
{
    /* In a full implementation, this would call IMP_Encoder_GetChnAttr() */
    (void)channel;
    (void)params;
    LOG("encoder_get_params not fully implemented (requires running IMP SDK)");
    return -1;
}

int encoder_set_bitrate(int channel, int bitrate_kbps)
{
    if (!g_imp_handle) return -1;

    typedef int (*set_bitrate_t)(int chn, int bitrate);
    set_bitrate_t set_br = dlsym(g_imp_handle, "IMP_Encoder_SetChnBitRate");
    if (!set_br) return -1;

    int ret = set_br(channel, bitrate_kbps);
    if (ret == 0) {
        LOG("Channel %d bitrate set to %d kbps", channel, bitrate_kbps);
    }
    return ret;
}

int encoder_set_gop(int channel, int gop)
{
    if (!g_imp_handle) return -1;

    typedef int (*set_gop_t)(int chn, int gop);
    set_gop_t fn = dlsym(g_imp_handle, "IMP_Encoder_SetChnGopLen");
    if (!fn) return -1;

    int ret = fn(channel, gop);
    if (ret == 0) {
        LOG("Channel %d GOP set to %d", channel, gop);
    }
    return ret;
}

int encoder_set_fps(int channel, int fps)
{
    if (!g_imp_handle) return -1;

    typedef int (*set_fps_t)(int chn, int fps_num, int fps_den);
    set_fps_t fn = dlsym(g_imp_handle, "IMP_Encoder_SetChnFPS");
    if (!fn) return -1;

    int ret = fn(channel, fps, 1);
    if (ret == 0) {
        LOG("Channel %d FPS set to %d", channel, fps);
    }
    return ret;
}

int encoder_request_idr(int channel)
{
    if (!g_imp_handle) return -1;

    typedef int (*req_idr_t)(int chn);
    req_idr_t fn = dlsym(g_imp_handle, "IMP_Encoder_RequestIDR");
    if (!fn) return -1;

    LOG("Channel %d: IDR requested", channel);
    return fn(channel);
}

int encoder_get_stats(int channel, enc_stats_t *stats)
{
    /* Stats would come from tracking frame counts in the encoder thread */
    (void)channel;
    if (stats) {
        memset(stats, 0, sizeof(*stats));
    }
    return 0;
}
