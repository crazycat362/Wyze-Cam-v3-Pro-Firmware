/*
 * ============================================================================
 * video_pipeline.c — T31 ISP/Encoder Video Pipeline Implementation
 * ============================================================================
 * Implements the Ingenic IMP-based video pipeline:
 *   Sensor → ISP → FrameSource → Encoder → Callback
 *
 * The T31 SoC provides hardware-accelerated ISP and H.264/H.265 encoding.
 * This module interfaces with the IMP SDK kernel modules:
 *   - tx-isp-t31.ko   (Image Signal Processor)
 *   - sensor driver    (GC2053, SC2336, etc.)
 *   - sinfo.ko         (Sensor info)
 *
 * The IMP API flow:
 *   1. IMP_System_Init()
 *   2. IMP_ISP_Open() → IMP_ISP_AddSensor() → IMP_ISP_EnableSensor()
 *   3. IMP_FrameSource_CreateChn() for each stream
 *   4. IMP_Encoder_CreateGroup() + IMP_Encoder_CreateChn()
 *   5. IMP_System_Bind() to connect pipeline stages
 *   6. IMP_FrameSource_EnableChn() to start capture
 *   7. IMP_Encoder_StartRecvPic() → poll for frames
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/time.h>

#include "video_pipeline.h"
#include "config.h"

/* IMP SDK library path on the device */
#define IMP_LIB_PATH    "/usr/lib/libimp.so"
#define ALOG_LIB_PATH   "/usr/lib/libalog.so"
#define SYSUTILS_PATH   "/usr/lib/libsysutils.so"

/* Sensor driver module paths */
#define SENSOR_GC2053_KO    "/lib/modules/sensor_gc2053_t31.ko"
#define SENSOR_SC2336_KO    "/lib/modules/sensor_sc2336_t31.ko"
#define ISP_DRIVER_KO       "/lib/modules/tx-isp-t31.ko"
#define SINFO_KO            "/lib/modules/sinfo.ko"
#define GPIO_KO             "/lib/modules/gpio.ko"
#define AUDIO_KO            "/lib/modules/audio.ko"

#define LOG_TAG "[VPIPE]"
#define LOG(fmt, ...) fprintf(stderr, LOG_TAG " " fmt "\n", ##__VA_ARGS__)
#define LOG_ERR(fmt, ...) fprintf(stderr, LOG_TAG " ERROR: " fmt "\n", ##__VA_ARGS__)

/* ── IMP SDK Function Typedefs ──────────────────────────────────────────── */

/*
 * These typedefs represent the IMP SDK functions we load dynamically.
 * On the actual device, these are provided by libimp.so.
 * Using dynamic loading allows building on the host without the SDK.
 */

/* System */
typedef int (*imp_system_init_t)(void);
typedef int (*imp_system_exit_t)(void);
typedef int (*imp_system_bind_t)(void *src, void *dst);
typedef int (*imp_system_unbind_t)(void *src, void *dst);

/* ISP */
typedef int (*imp_isp_open_t)(void);
typedef int (*imp_isp_close_t)(void);
typedef int (*imp_isp_add_sensor_t)(void *sensor_info);
typedef int (*imp_isp_enable_sensor_t)(void);
typedef int (*imp_isp_disable_sensor_t)(void);
typedef int (*imp_isp_enable_tuning_t)(void);

/* FrameSource */
typedef int (*imp_fs_create_chn_t)(int chn, void *attr);
typedef int (*imp_fs_destroy_chn_t)(int chn);
typedef int (*imp_fs_enable_chn_t)(int chn);
typedef int (*imp_fs_disable_chn_t)(int chn);
typedef int (*imp_fs_set_chn_attr_t)(int chn, void *attr);

/* Encoder */
typedef int (*imp_enc_create_group_t)(int grp);
typedef int (*imp_enc_destroy_group_t)(int grp);
typedef int (*imp_enc_create_chn_t)(int grp, void *attr);
typedef int (*imp_enc_destroy_chn_t)(int grp);
typedef int (*imp_enc_start_recv_t)(int chn);
typedef int (*imp_enc_stop_recv_t)(int chn);
typedef int (*imp_enc_poll_stream_t)(int chn, uint32_t timeout_ms);
typedef int (*imp_enc_get_stream_t)(int chn, void *stream, int block);
typedef int (*imp_enc_release_stream_t)(int chn, void *stream);
typedef int (*imp_enc_request_idr_t)(int chn);

/* ── Dynamic Library Handle ─────────────────────────────────────────────── */

static void *g_imp_handle = NULL;
static void *g_alog_handle = NULL;

/* ── Sensor Database ────────────────────────────────────────────────────── */

static const sensor_info_t g_sensors[] = {
    {
        .name = "gc2053",
        .width = 1920,
        .height = 1080,
        .fps = 25,
        .i2c_addr = 0x37,
        .driver_path = SENSOR_GC2053_KO,
    },
    {
        .name = "sc2336",
        .width = 1920,
        .height = 1080,
        .fps = 25,
        .i2c_addr = 0x30,
        .driver_path = SENSOR_SC2336_KO,
    },
    /* Add more sensors here */
};

#define NUM_SENSORS (sizeof(g_sensors) / sizeof(g_sensors[0]))

/* ── Helper Functions ───────────────────────────────────────────────────── */

static uint64_t get_timestamp_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000ULL + tv.tv_usec;
}

static int load_kernel_module(const char *path, const char *params)
{
    char cmd[512];

    /* Check if module exists */
    if (access(path, F_OK) != 0) {
        LOG_ERR("Kernel module not found: %s", path);
        return -1;
    }

    if (params && params[0]) {
        snprintf(cmd, sizeof(cmd), "insmod %s %s", path, params);
    } else {
        snprintf(cmd, sizeof(cmd), "insmod %s", path);
    }

    LOG("Loading kernel module: %s", cmd);
    int ret = system(cmd);
    if (ret != 0) {
        /* Module might already be loaded */
        LOG("Module load returned %d (may already be loaded)", ret);
    }
    return 0;
}

static const sensor_info_t *find_sensor(const char *name)
{
    for (size_t i = 0; i < NUM_SENSORS; i++) {
        if (strcmp(g_sensors[i].name, name) == 0) {
            return &g_sensors[i];
        }
    }
    return NULL;
}

/* ── Kernel Module Loading ──────────────────────────────────────────────── */

static int load_isp_modules(const sensor_info_t *sensor)
{
    int ret;

    /* Load sinfo module */
    ret = load_kernel_module(SINFO_KO, NULL);

    /* Load GPIO module */
    ret = load_kernel_module(GPIO_KO, NULL);

    /* Load ISP driver with sensor parameters */
    char isp_params[256];
    snprintf(isp_params, sizeof(isp_params),
             "sensor_name=%s sensor_i2c_addr=0x%02x",
             sensor->name, sensor->i2c_addr);
    ret = load_kernel_module(ISP_DRIVER_KO, isp_params);
    if (ret < 0) return ret;

    /* Load sensor driver */
    char sensor_params[256];
    snprintf(sensor_params, sizeof(sensor_params),
             "width=%d height=%d fps=%d",
             sensor->width, sensor->height, sensor->fps);
    ret = load_kernel_module(sensor->driver_path, sensor_params);
    if (ret < 0) return ret;

    /* Short delay for modules to initialize */
    usleep(500000);

    return 0;
}

/* ── IMP SDK Initialization ─────────────────────────────────────────────── */

static int imp_sdk_init(video_pipeline_t *vp)
{
    /*
     * On the actual device, we would:
     * 1. dlopen("libimp.so") and load all function pointers
     * 2. Call IMP_System_Init()
     * 3. Call IMP_ISP_Open()
     * 4. Call IMP_ISP_AddSensor() with sensor parameters
     * 5. Call IMP_ISP_EnableSensor()
     *
     * For now, we implement this through direct system calls
     * and /dev/imp* device nodes.
     */

    /* Try to load IMP library dynamically */
    g_alog_handle = dlopen(ALOG_LIB_PATH, RTLD_NOW | RTLD_GLOBAL);
    if (!g_alog_handle) {
        LOG("Warning: alog library not found (non-device build?)");
    }

    g_imp_handle = dlopen(IMP_LIB_PATH, RTLD_NOW);
    if (!g_imp_handle) {
        LOG("Warning: IMP library not found: %s", dlerror());
        LOG("This is expected when building/testing on host");
        LOG("On device, libimp.so must be present at %s", IMP_LIB_PATH);
        return -1;
    }

    /* Load function pointers */
    imp_system_init_t sys_init = dlsym(g_imp_handle, "IMP_System_Init");
    if (!sys_init) {
        LOG_ERR("Cannot find IMP_System_Init: %s", dlerror());
        return -1;
    }

    imp_isp_open_t isp_open = dlsym(g_imp_handle, "IMP_ISP_Open");
    imp_isp_add_sensor_t isp_add_sensor = dlsym(g_imp_handle, "IMP_ISP_AddSensor");
    imp_isp_enable_sensor_t isp_enable = dlsym(g_imp_handle, "IMP_ISP_EnableSensor");
    imp_isp_enable_tuning_t isp_tuning = dlsym(g_imp_handle, "IMP_ISP_EnableTuning");

    /* Initialize IMP system */
    int ret = sys_init();
    if (ret < 0) {
        LOG_ERR("IMP_System_Init failed: %d", ret);
        return ret;
    }
    LOG("IMP system initialized");

    /* Open ISP */
    if (isp_open) {
        ret = isp_open();
        if (ret < 0) {
            LOG_ERR("IMP_ISP_Open failed: %d", ret);
            return ret;
        }
        LOG("ISP opened");
    }

    /* Add sensor */
    if (isp_add_sensor) {
        /*
         * IMPSensorInfo structure (from IMP SDK):
         * typedef struct {
         *     char name[32];
         *     IMPSensorControlBusType cbus_type;  // I2C
         *     union {
         *         struct { char type[20]; int addr; int i2c_adapter_id; } i2c;
         *     };
         *     unsigned int rst_gpio;
         *     unsigned int pwdn_gpio;
         *     unsigned int power_gpio;
         * } IMPSensorInfo;
         */

        /* We construct the sensor info struct based on the sensor model */
        struct {
            char name[32];
            int cbus_type;
            struct { char type[20]; int addr; int adapter_id; } i2c;
            unsigned int rst_gpio;
            unsigned int pwdn_gpio;
            unsigned int power_gpio;
        } si;

        memset(&si, 0, sizeof(si));
        strncpy(si.name, vp->sensor.name, sizeof(si.name) - 1);
        si.cbus_type = 0; /* I2C */
        strncpy(si.i2c.type, "tx-isp-i2c", sizeof(si.i2c.type) - 1);
        si.i2c.addr = vp->sensor.i2c_addr;
        si.i2c.adapter_id = 0;

        ret = isp_add_sensor(&si);
        if (ret < 0) {
            LOG_ERR("IMP_ISP_AddSensor failed: %d", ret);
            return ret;
        }
        LOG("Sensor '%s' added (I2C addr: 0x%02x)", vp->sensor.name, vp->sensor.i2c_addr);
    }

    /* Enable sensor */
    if (isp_enable) {
        ret = isp_enable();
        if (ret < 0) {
            LOG_ERR("IMP_ISP_EnableSensor failed: %d", ret);
            return ret;
        }
        LOG("Sensor enabled");
    }

    /* Enable ISP tuning */
    if (isp_tuning) {
        isp_tuning();
        LOG("ISP tuning enabled");
    }

    return 0;
}

/* ── FrameSource Configuration ──────────────────────────────────────────── */

static int create_framesource(video_pipeline_t *vp, int chn)
{
    if (!g_imp_handle) return -1;

    imp_fs_create_chn_t fs_create = dlsym(g_imp_handle, "IMP_FrameSource_CreateChn");
    imp_fs_set_chn_attr_t fs_set_attr = dlsym(g_imp_handle, "IMP_FrameSource_SetChnAttr");

    if (!fs_create) {
        LOG_ERR("Cannot find IMP_FrameSource_CreateChn");
        return -1;
    }

    /*
     * IMPFSChnAttr structure:
     * typedef struct {
     *     int picWidth;
     *     int picHeight;
     *     IMPPixelFormat pixFmt;
     *     IMPFSChnCrop crop;
     *     IMPFSChnScaler scaler;
     *     int outFrmRateNum;
     *     int outFrmRateDen;
     *     int nrVBs;
     *     IMPFSChnType type;
     * } IMPFSChnAttr;
     */

    struct {
        int pic_width;
        int pic_height;
        int pix_fmt;        /* NV12 = 0x422 */
        struct { int enable; int x, y, w, h; } crop;
        struct { int enable; int w, h; } scaler;
        int fps_num;
        int fps_den;
        int num_vbs;
        int type;
    } fs_attr;

    memset(&fs_attr, 0, sizeof(fs_attr));
    fs_attr.pic_width = vp->channels[chn].width;
    fs_attr.pic_height = vp->channels[chn].height;
    fs_attr.pix_fmt = 0x422;  /* NV12 */
    fs_attr.fps_num = vp->channels[chn].fps;
    fs_attr.fps_den = 1;
    fs_attr.num_vbs = 2;
    fs_attr.type = 0;

    /* If sub-stream, enable scaler */
    if (chn > 0 && (vp->channels[chn].width < vp->sensor.width)) {
        fs_attr.scaler.enable = 1;
        fs_attr.scaler.w = vp->channels[chn].width;
        fs_attr.scaler.h = vp->channels[chn].height;
    }

    int ret = fs_create(chn, &fs_attr);
    if (ret < 0) {
        LOG_ERR("IMP_FrameSource_CreateChn(%d) failed: %d", chn, ret);
        return ret;
    }

    LOG("FrameSource channel %d created: %dx%d @ %d fps",
        chn, fs_attr.pic_width, fs_attr.pic_height, fs_attr.fps_num);

    return 0;
}

/* ── Encoder Configuration ──────────────────────────────────────────────── */

static int create_encoder(video_pipeline_t *vp, int chn)
{
    if (!g_imp_handle) return -1;

    imp_enc_create_group_t enc_create_grp = dlsym(g_imp_handle, "IMP_Encoder_CreateGroup");
    imp_enc_create_chn_t enc_create_chn = dlsym(g_imp_handle, "IMP_Encoder_CreateChn");

    if (!enc_create_grp || !enc_create_chn) {
        LOG_ERR("Cannot find encoder functions");
        return -1;
    }

    /* Create encoder group */
    int ret = enc_create_grp(chn);
    if (ret < 0) {
        LOG_ERR("IMP_Encoder_CreateGroup(%d) failed: %d", chn, ret);
        return ret;
    }

    /*
     * Encoder channel attributes — this is a simplified version.
     * The actual IMP SDK structure is quite large and version-dependent.
     * Key parameters:
     * - Codec: H.264 (1) or H.265 (2)
     * - Profile: Baseline (66), Main (77), High (100)
     * - Rate control: CBR (0), VBR (1), FIXQP (2)
     * - Resolution, bitrate, GOP
     */

    struct {
        int enc_type;       /* 0=H264, 1=H265 */
        struct {
            int width;
            int height;
            int max_group_of_pic;
            int profile;
        } enc_attr;
        struct {
            int mode;           /* CBR=0, VBR=1 */
            int max_bitrate;    /* kbps */
            int max_fps_num;
            int max_fps_den;
            int stat_time;      /* CBR statistics time */
            int max_qp;
            int min_qp;
        } rc_attr;
    } enc_chn_attr;

    memset(&enc_chn_attr, 0, sizeof(enc_chn_attr));

    /* Codec type */
    if (strcmp(vp->channels[chn].codec, "h265") == 0) {
        enc_chn_attr.enc_type = 1;
    } else {
        enc_chn_attr.enc_type = 0; /* H.264 default */
    }

    enc_chn_attr.enc_attr.width = vp->channels[chn].width;
    enc_chn_attr.enc_attr.height = vp->channels[chn].height;
    enc_chn_attr.enc_attr.max_group_of_pic = vp->channels[chn].gop;
    enc_chn_attr.enc_attr.profile = vp->channels[chn].profile;

    enc_chn_attr.rc_attr.mode = vp->channels[chn].rc_mode;
    enc_chn_attr.rc_attr.max_bitrate = vp->channels[chn].bitrate;
    enc_chn_attr.rc_attr.max_fps_num = vp->channels[chn].fps;
    enc_chn_attr.rc_attr.max_fps_den = 1;
    enc_chn_attr.rc_attr.stat_time = 2;
    enc_chn_attr.rc_attr.max_qp = 45;
    enc_chn_attr.rc_attr.min_qp = 15;

    ret = enc_create_chn(chn, &enc_chn_attr);
    if (ret < 0) {
        LOG_ERR("IMP_Encoder_CreateChn(%d) failed: %d", chn, ret);
        return ret;
    }

    LOG("Encoder channel %d created: %s %dx%d @ %d kbps, GOP=%d",
        chn,
        enc_chn_attr.enc_type == 0 ? "H.264" : "H.265",
        enc_chn_attr.enc_attr.width,
        enc_chn_attr.enc_attr.height,
        enc_chn_attr.rc_attr.max_bitrate,
        enc_chn_attr.enc_attr.max_group_of_pic);

    return 0;
}

/* ── Bind Pipeline Stages ───────────────────────────────────────────────── */

static int bind_pipeline(video_pipeline_t *vp, int chn)
{
    if (!g_imp_handle) return -1;

    imp_system_bind_t sys_bind = dlsym(g_imp_handle, "IMP_System_Bind");
    if (!sys_bind) {
        LOG_ERR("Cannot find IMP_System_Bind");
        return -1;
    }

    /*
     * IMP pipeline binding:
     *   FrameSource[chn].output(0) → Encoder[chn].input
     *
     * IMPCell structure:
     * typedef struct { DEV_ID_FS/DEV_ID_ENC, group, output } IMPCell;
     */

    struct { int dev_id; int grp_id; int output_id; } src, dst;

    /* Source: FrameSource channel output */
    src.dev_id = 1;     /* DEV_ID_FS */
    src.grp_id = chn;
    src.output_id = 0;

    /* Destination: Encoder group input */
    dst.dev_id = 4;     /* DEV_ID_ENC */
    dst.grp_id = chn;
    dst.output_id = 0;

    int ret = sys_bind(&src, &dst);
    if (ret < 0) {
        LOG_ERR("Bind FS[%d] → ENC[%d] failed: %d", chn, chn, ret);
        return ret;
    }

    LOG("Bound FS[%d] → ENC[%d]", chn, chn);
    return 0;
}

/* ── Encoder Frame Capture Thread ───────────────────────────────────────── */

static void *encoder_thread(void *arg)
{
    struct { video_pipeline_t *vp; int chn; } *ctx = arg;
    video_pipeline_t *vp = ctx->vp;
    int chn = ctx->chn;
    free(ctx);

    LOG("Encoder thread started for channel %d", chn);

    /* Get function pointers */
    imp_enc_start_recv_t enc_start = dlsym(g_imp_handle, "IMP_Encoder_StartRecvPic");
    imp_enc_poll_stream_t enc_poll = dlsym(g_imp_handle, "IMP_Encoder_PollingStream");
    imp_enc_get_stream_t enc_get = dlsym(g_imp_handle, "IMP_Encoder_GetStream");
    imp_enc_release_stream_t enc_release = dlsym(g_imp_handle, "IMP_Encoder_ReleaseStream");

    if (!enc_start || !enc_poll || !enc_get || !enc_release) {
        LOG_ERR("Cannot find encoder stream functions");
        vp->enc_running[chn] = 0;
        return NULL;
    }

    /* Start receiving encoded frames */
    int ret = enc_start(chn);
    if (ret < 0) {
        LOG_ERR("IMP_Encoder_StartRecvPic(%d) failed: %d", chn, ret);
        vp->enc_running[chn] = 0;
        return NULL;
    }

    /* Frame polling loop */
    while (vp->enc_running[chn]) {
        /* Poll for new frame (100ms timeout) */
        ret = enc_poll(chn, 100);
        if (ret < 0) {
            /* Timeout or error — try again */
            continue;
        }

        /*
         * IMPEncoderStream structure (simplified):
         * typedef struct {
         *     uint32_t phyAddr;
         *     uint32_t virAddr;
         *     uint32_t streamSize;
         *     IMPEncoderPack *pack;
         *     uint32_t packCount;
         *     uint32_t seq;
         *     union {
         *         IMPEncoderStreamH264Info h264;
         *         IMPEncoderStreamH265Info h265;
         *     };
         * } IMPEncoderStream;
         */

        struct {
            uint32_t phy_addr;
            uint32_t vir_addr;
            uint32_t stream_size;
            void *pack;
            uint32_t pack_count;
            uint32_t seq;
            /* H264/H265 info follows */
            uint8_t info[128];
        } stream;

        memset(&stream, 0, sizeof(stream));

        ret = enc_get(chn, &stream, 1);
        if (ret < 0) {
            LOG_ERR("IMP_Encoder_GetStream(%d) failed: %d", chn, ret);
            continue;
        }

        /* Build video frame for callback */
        if (stream.stream_size > 0 && stream.vir_addr && vp->callback) {
            video_frame_t frame;
            frame.data = (uint8_t *)(uintptr_t)stream.vir_addr;
            frame.size = stream.stream_size;
            frame.timestamp = get_timestamp_us();
            frame.channel = chn;
            frame.seq = stream.seq;

            /*
             * Determine frame type by inspecting the NAL unit header.
             * H.264: NAL type = data[4] & 0x1F
             *   5 = IDR slice (I-frame)
             *   1 = Non-IDR slice (P/B-frame)
             *   7 = SPS, 8 = PPS (also key-frame related)
             */
            if (frame.size >= 5) {
                uint8_t nal_type = frame.data[4] & 0x1F;
                if (nal_type == 5 || nal_type == 7 || nal_type == 8) {
                    frame.type = FRAME_TYPE_I;
                } else {
                    frame.type = FRAME_TYPE_P;
                }
            } else {
                frame.type = FRAME_TYPE_P;
            }

            /* Call the registered callback */
            vp->callback(&frame, vp->callback_userdata);

            vp->total_frames[chn]++;
            vp->total_bytes[chn] += frame.size;
        }

        /* Release the stream buffer back to encoder */
        enc_release(chn, &stream);
    }

    /* Stop receiving */
    imp_enc_stop_recv_t enc_stop = dlsym(g_imp_handle, "IMP_Encoder_StopRecvPic");
    if (enc_stop) enc_stop(chn);

    LOG("Encoder thread stopped for channel %d", chn);
    return NULL;
}

/* ── Public API ─────────────────────────────────────────────────────────── */

int video_pipeline_init(video_pipeline_t *vp, const rtsp_config_t *config)
{
    int ret;

    memset(vp, 0, sizeof(*vp));
    vp->state = VP_STATE_IDLE;

    /* Find sensor */
    const sensor_info_t *sensor = find_sensor(config->sensor_name);
    if (!sensor) {
        LOG_ERR("Unknown sensor: %s", config->sensor_name);
        LOG("Supported sensors:");
        for (size_t i = 0; i < NUM_SENSORS; i++) {
            LOG("  %s (%dx%d)", g_sensors[i].name, g_sensors[i].width, g_sensors[i].height);
        }
        return -1;
    }
    memcpy(&vp->sensor, sensor, sizeof(sensor_info_t));

    /* Configure channels from config */
    vp->num_channels = 0;
    for (int i = 0; i < MAX_STREAMS && i < VP_MAX_CHANNELS; i++) {
        if (!config->stream[i].enabled) continue;

        vp->channels[i].enabled = 1;
        vp->channels[i].width = config->stream[i].width;
        vp->channels[i].height = config->stream[i].height;
        vp->channels[i].fps = config->stream[i].fps;
        vp->channels[i].bitrate = config->stream[i].bitrate;
        vp->channels[i].gop = config->stream[i].gop;
        vp->channels[i].profile = config->stream[i].profile;
        vp->channels[i].rc_mode = config->stream[i].rc_mode;
        strncpy(vp->channels[i].codec, config->stream[i].codec,
                sizeof(vp->channels[i].codec) - 1);
        vp->num_channels++;
    }

    if (vp->num_channels == 0) {
        LOG_ERR("No channels configured");
        return -1;
    }

    /* Load kernel modules */
    LOG("Loading kernel modules for sensor '%s'...", sensor->name);
    ret = load_isp_modules(sensor);
    if (ret < 0) {
        LOG_ERR("Failed to load ISP modules");
        /* Don't fail — modules might already be loaded */
    }

    /* Initialize IMP SDK */
    LOG("Initializing IMP SDK...");
    ret = imp_sdk_init(vp);
    if (ret < 0) {
        LOG_ERR("IMP SDK initialization failed");
        LOG("Make sure you're running on a T31 device with IMP libraries installed");
        return ret;
    }

    /* Create FrameSource channels */
    for (int i = 0; i < VP_MAX_CHANNELS; i++) {
        if (!vp->channels[i].enabled) continue;

        ret = create_framesource(vp, i);
        if (ret < 0) return ret;

        ret = create_encoder(vp, i);
        if (ret < 0) return ret;

        ret = bind_pipeline(vp, i);
        if (ret < 0) return ret;
    }

    vp->state = VP_STATE_INITIALIZED;
    LOG("Video pipeline initialized (%d channels)", vp->num_channels);

    return 0;
}

int video_pipeline_start(video_pipeline_t *vp)
{
    if (vp->state != VP_STATE_INITIALIZED) {
        LOG_ERR("Pipeline not initialized (state=%d)", vp->state);
        return -1;
    }

    if (!g_imp_handle) {
        LOG_ERR("IMP library not loaded");
        return -1;
    }

    /* Enable FrameSource channels */
    imp_fs_enable_chn_t fs_enable = dlsym(g_imp_handle, "IMP_FrameSource_EnableChn");
    if (fs_enable) {
        for (int i = 0; i < VP_MAX_CHANNELS; i++) {
            if (!vp->channels[i].enabled) continue;
            int ret = fs_enable(i);
            if (ret < 0) {
                LOG_ERR("IMP_FrameSource_EnableChn(%d) failed: %d", i, ret);
                return ret;
            }
            LOG("FrameSource channel %d enabled", i);
        }
    }

    /* Start encoder threads */
    for (int i = 0; i < VP_MAX_CHANNELS; i++) {
        if (!vp->channels[i].enabled) continue;

        struct { video_pipeline_t *vp; int chn; } *ctx;
        ctx = malloc(sizeof(*ctx));
        ctx->vp = vp;
        ctx->chn = i;

        vp->enc_running[i] = 1;
        int ret = pthread_create(&vp->enc_thread[i], NULL, encoder_thread, ctx);
        if (ret != 0) {
            LOG_ERR("Failed to create encoder thread %d: %s", i, strerror(ret));
            free(ctx);
            vp->enc_running[i] = 0;
            return -1;
        }
        LOG("Encoder thread %d started", i);
    }

    vp->state = VP_STATE_RUNNING;
    LOG("Video pipeline started");

    return 0;
}

void video_pipeline_stop(video_pipeline_t *vp)
{
    if (vp->state != VP_STATE_RUNNING) return;

    LOG("Stopping video pipeline...");

    /* Signal encoder threads to stop */
    for (int i = 0; i < VP_MAX_CHANNELS; i++) {
        vp->enc_running[i] = 0;
    }

    /* Wait for threads to finish */
    for (int i = 0; i < VP_MAX_CHANNELS; i++) {
        if (vp->channels[i].enabled && vp->enc_thread[i]) {
            pthread_join(vp->enc_thread[i], NULL);
            LOG("Encoder thread %d joined", i);
        }
    }

    /* Disable FrameSource channels */
    if (g_imp_handle) {
        imp_fs_disable_chn_t fs_disable = dlsym(g_imp_handle, "IMP_FrameSource_DisableChn");
        if (fs_disable) {
            for (int i = 0; i < VP_MAX_CHANNELS; i++) {
                if (vp->channels[i].enabled) {
                    fs_disable(i);
                }
            }
        }
    }

    vp->state = VP_STATE_INITIALIZED;
    LOG("Video pipeline stopped");
}

void video_pipeline_destroy(video_pipeline_t *vp)
{
    if (vp->state == VP_STATE_RUNNING) {
        video_pipeline_stop(vp);
    }

    if (g_imp_handle) {
        /* Unbind pipeline */
        imp_system_unbind_t sys_unbind = dlsym(g_imp_handle, "IMP_System_UnBind");

        /* Destroy encoder channels */
        imp_enc_destroy_chn_t enc_destroy = dlsym(g_imp_handle, "IMP_Encoder_DestroyChn");
        imp_enc_destroy_group_t enc_destroy_grp = dlsym(g_imp_handle, "IMP_Encoder_DestroyGroup");

        /* Destroy FrameSource channels */
        imp_fs_destroy_chn_t fs_destroy = dlsym(g_imp_handle, "IMP_FrameSource_DestroyChn");

        for (int i = VP_MAX_CHANNELS - 1; i >= 0; i--) {
            if (!vp->channels[i].enabled) continue;

            if (sys_unbind) {
                struct { int dev_id; int grp_id; int output_id; } src, dst;
                src.dev_id = 1; src.grp_id = i; src.output_id = 0;
                dst.dev_id = 4; dst.grp_id = i; dst.output_id = 0;
                sys_unbind(&src, &dst);
            }

            if (enc_destroy) enc_destroy(i);
            if (enc_destroy_grp) enc_destroy_grp(i);
            if (fs_destroy) fs_destroy(i);
        }

        /* Disable and close ISP */
        imp_isp_disable_sensor_t isp_disable = dlsym(g_imp_handle, "IMP_ISP_DisableSensor");
        imp_isp_close_t isp_close = dlsym(g_imp_handle, "IMP_ISP_Close");
        imp_system_exit_t sys_exit = dlsym(g_imp_handle, "IMP_System_Exit");

        if (isp_disable) isp_disable();
        if (isp_close) isp_close();
        if (sys_exit) sys_exit();

        dlclose(g_imp_handle);
        g_imp_handle = NULL;
    }

    if (g_alog_handle) {
        dlclose(g_alog_handle);
        g_alog_handle = NULL;
    }

    vp->state = VP_STATE_IDLE;
    LOG("Video pipeline destroyed");
}

void video_pipeline_set_callback(video_pipeline_t *vp,
                                  frame_callback_t cb, void *userdata)
{
    vp->callback = cb;
    vp->callback_userdata = userdata;
}

int video_pipeline_request_idr(video_pipeline_t *vp, int channel)
{
    if (!g_imp_handle) return -1;
    if (channel < 0 || channel >= VP_MAX_CHANNELS) return -1;

    imp_enc_request_idr_t req_idr = dlsym(g_imp_handle, "IMP_Encoder_RequestIDR");
    if (!req_idr) return -1;

    LOG("Requesting IDR for channel %d", channel);
    return req_idr(channel);
}

void video_pipeline_get_stats(const video_pipeline_t *vp, int channel,
                               uint64_t *frames, uint64_t *bytes, uint64_t *dropped)
{
    if (channel < 0 || channel >= VP_MAX_CHANNELS) return;

    if (frames)  *frames = vp->total_frames[channel];
    if (bytes)   *bytes = vp->total_bytes[channel];
    if (dropped) *dropped = vp->dropped_frames[channel];
}
