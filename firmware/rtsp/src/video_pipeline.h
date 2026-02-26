/*
 * ============================================================================
 * video_pipeline.h — T31 ISP/Encoder Video Pipeline
 * ============================================================================
 * Manages the complete video pipeline:
 *   Sensor → ISP → FrameSource → Encoder → Frame Callback
 *
 * Uses the Ingenic IMP (Ingenic Media Platform) SDK.
 * ============================================================================
 */

#ifndef VIDEO_PIPELINE_H
#define VIDEO_PIPELINE_H

#include <stdint.h>
#include <pthread.h>
#include "config.h"

/* IMP SDK forward declarations
 * These would normally come from <imp/imp_system.h>, <imp/imp_isp.h>, etc.
 * We declare the essential structures here for portability. */

/* Maximum supported channels */
#define VP_MAX_CHANNELS     2
#define VP_FRAME_POOL_SIZE  8

/* Frame types */
typedef enum {
    FRAME_TYPE_I = 0,   /* IDR / Keyframe */
    FRAME_TYPE_P = 1,   /* P-frame */
    FRAME_TYPE_B = 2,   /* B-frame (rarely used) */
} frame_type_t;

/* Encoded frame from the hardware encoder */
typedef struct {
    uint8_t     *data;          /* NAL unit data (including start code) */
    uint32_t    size;           /* Frame data size in bytes */
    uint64_t    timestamp;      /* Frame timestamp (microseconds) */
    frame_type_t type;          /* I, P, or B frame */
    int         channel;        /* Stream channel (0 or 1) */
    uint32_t    seq;            /* Frame sequence number */
} video_frame_t;

/* Frame callback — called when a new encoded frame is available */
typedef void (*frame_callback_t)(const video_frame_t *frame, void *userdata);

/* Sensor info */
typedef struct {
    char        name[64];       /* Sensor model (e.g., "gc2053") */
    int         width;          /* Max sensor width */
    int         height;         /* Max sensor height */
    int         fps;            /* Max framerate */
    int         i2c_addr;       /* I2C address */
    char        driver_path[256]; /* Path to .ko driver module */
} sensor_info_t;

/* Channel configuration (corresponds to one encoder stream) */
typedef struct {
    int         enabled;
    int         width;
    int         height;
    int         fps;
    int         bitrate;        /* kbps */
    int         gop;
    int         profile;
    int         rc_mode;
    char        codec[16];
} channel_config_t;

/* Pipeline state */
typedef enum {
    VP_STATE_IDLE = 0,
    VP_STATE_INITIALIZED,
    VP_STATE_RUNNING,
    VP_STATE_ERROR,
} vp_state_t;

/* Main pipeline structure */
typedef struct {
    vp_state_t          state;
    sensor_info_t       sensor;
    channel_config_t    channels[VP_MAX_CHANNELS];
    int                 num_channels;

    /* Frame callback */
    frame_callback_t    callback;
    void                *callback_userdata;

    /* Internal threads */
    pthread_t           enc_thread[VP_MAX_CHANNELS];
    int                 enc_running[VP_MAX_CHANNELS];

    /* Statistics */
    uint64_t            total_frames[VP_MAX_CHANNELS];
    uint64_t            total_bytes[VP_MAX_CHANNELS];
    uint64_t            dropped_frames[VP_MAX_CHANNELS];

    /* IMP handles (opaque) */
    void                *imp_system;
    void                *imp_isp;
    void                *imp_fs[VP_MAX_CHANNELS];
    void                *imp_enc[VP_MAX_CHANNELS];
} video_pipeline_t;

/* ── API ── */

/**
 * Initialize the video pipeline with the given configuration.
 * Loads sensor driver, initializes ISP, creates encoder channels.
 * Returns 0 on success, negative on error.
 */
int video_pipeline_init(video_pipeline_t *vp, const rtsp_config_t *config);

/**
 * Start the video pipeline — begins capturing and encoding frames.
 * The frame callback will be called for each encoded frame.
 * Returns 0 on success, negative on error.
 */
int video_pipeline_start(video_pipeline_t *vp);

/**
 * Stop the video pipeline.
 */
void video_pipeline_stop(video_pipeline_t *vp);

/**
 * Destroy the video pipeline and free all resources.
 */
void video_pipeline_destroy(video_pipeline_t *vp);

/**
 * Set the frame callback function.
 * Called from encoder threads when a new frame is available.
 */
void video_pipeline_set_callback(video_pipeline_t *vp,
                                  frame_callback_t cb, void *userdata);

/**
 * Request an IDR (keyframe) from a specific channel.
 * Used when a new RTSP client connects.
 */
int video_pipeline_request_idr(video_pipeline_t *vp, int channel);

/**
 * Get pipeline statistics.
 */
void video_pipeline_get_stats(const video_pipeline_t *vp, int channel,
                               uint64_t *frames, uint64_t *bytes, uint64_t *dropped);

#endif /* VIDEO_PIPELINE_H */
