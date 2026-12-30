// SPDX-License-Identifier: GPL-2.0-only
/*
 * waydroid-sensord.c — Native Qualcomm Sensor Core (SSC) to Waydroid
 * android.hardware.sensors@1.0::ISensors HAL daemon for the Lenovo Yoga Tab
 * Plus (TB520FU / SM8650).
 *
 * Waydroid's container manager automatically launches:
 *   waydroid-sensord /dev/anbox-hwbinder
 * when this binary is installed in PATH (and omits waydroid.stub_sensors_hal).
 *
 * Talks directly to Qualcomm SSC (QRTR service 400) over AF_QIPCRTR so gaming
 * gyroscope and accelerometer streams run dynamically up to 208 Hz per
 * Android's batch() samplingPeriodNs request instead of libssc's 26 Hz floor.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/qrtr.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <glib.h>
#include <glib-unix.h>
#include <gbinder.h>

/* ---------- Android android.hardware.sensors@1.0::ISensors ABI ---------- */

#define ISENSORS_IFACE "android.hardware.sensors@1.0::ISensors"
#define ISENSORS_NAME  "default"

enum {
    TX_GET_SENSORS_LIST        = GBINDER_FIRST_CALL_TRANSACTION,     /* 1 */
    TX_SET_OPERATION_MODE      = GBINDER_FIRST_CALL_TRANSACTION + 1, /* 2 */
    TX_ACTIVATE                = GBINDER_FIRST_CALL_TRANSACTION + 2, /* 3 */
    TX_POLL                    = GBINDER_FIRST_CALL_TRANSACTION + 3, /* 4 */
    TX_BATCH                   = GBINDER_FIRST_CALL_TRANSACTION + 4, /* 5 */
    TX_FLUSH                   = GBINDER_FIRST_CALL_TRANSACTION + 5, /* 6 */
    TX_INJECT_SENSOR_DATA      = GBINDER_FIRST_CALL_TRANSACTION + 6, /* 7 */
    TX_REGISTER_DIRECT_CHANNEL = GBINDER_FIRST_CALL_TRANSACTION + 7, /* 8 */
    TX_UNREGISTER_DIRECT_CHAN  = GBINDER_FIRST_CALL_TRANSACTION + 8, /* 9 */
    TX_CONFIG_DIRECT_REPORT    = GBINDER_FIRST_CALL_TRANSACTION + 9, /* 10 */
};

enum {
    RESULT_OK                = 0,
    RESULT_PERMISSION_DENIED = -1,
    RESULT_NO_MEMORY         = -12,
    RESULT_BAD_VALUE         = -22,
    RESULT_INVALID_OPERATION = -38,
};

enum {
    SENSOR_TYPE_META_DATA            = 0,
    SENSOR_TYPE_ACCELEROMETER        = 1,
    SENSOR_TYPE_MAGNETIC_FIELD       = 2,
    SENSOR_TYPE_GYROSCOPE            = 4,
    SENSOR_TYPE_LIGHT                = 5,
    SENSOR_TYPE_PROXIMITY            = 8,
    SENSOR_TYPE_GRAVITY              = 9,
    SENSOR_TYPE_LINEAR_ACCELERATION  = 10,
    SENSOR_TYPE_GAME_ROTATION_VECTOR = 15,
};

enum {
    SENSOR_FLAG_WAKE_UP         = 1u << 0,
    SENSOR_FLAG_CONTINUOUS_MODE = 0u << 1,
    SENSOR_FLAG_ON_CHANGE_MODE  = 1u << 1,
};

enum {
    META_DATA_FLUSH_COMPLETE = 1,
    SENSOR_STATUS_ACCURACY_HIGH = 3,
};

typedef struct {
    int32_t           sensor_handle;
    int32_t           _pad0;
    GBinderHidlString name;
    GBinderHidlString vendor;
    int32_t           version;
    int32_t           type;
    GBinderHidlString type_as_string;
    float             max_range;
    float             resolution;
    float             power;
    int32_t           min_delay;
    uint32_t          fifo_reserved_event_count;
    uint32_t          fifo_max_event_count;
    GBinderHidlString required_permission;
    int32_t           max_delay;
    uint32_t          flags;
} HidlSensorInfo;

G_STATIC_ASSERT(sizeof(HidlSensorInfo) == 112);

typedef union {
    struct {
        float  x, y, z;
        int8_t status;
    } vec3;
    struct {
        float x, y, z, w;
    } vec4;
    float scalar;
    struct {
        uint32_t what;
    } meta;
    uint8_t raw[64];
} HidlEventPayload;

G_STATIC_ASSERT(sizeof(HidlEventPayload) == 64);

typedef struct {
    int64_t          timestamp;
    int32_t          sensor_handle;
    int32_t          sensor_type;
    HidlEventPayload u;
} HidlSensorEvent;

G_STATIC_ASSERT(sizeof(HidlSensorEvent) == 80);

static const GBinderWriterField sensor_info_fields[] = {
    GBINDER_WRITER_FIELD_HIDL_STRING(HidlSensorInfo, name),
    GBINDER_WRITER_FIELD_HIDL_STRING(HidlSensorInfo, vendor),
    GBINDER_WRITER_FIELD_HIDL_STRING(HidlSensorInfo, type_as_string),
    GBINDER_WRITER_FIELD_HIDL_STRING(HidlSensorInfo, required_permission),
    GBINDER_WRITER_FIELD_END()
};

static const GBinderWriterType sensor_info_type = {
    GBINDER_WRITER_STRUCT_NAME_AND_SIZE(HidlSensorInfo),
    sensor_info_fields
};

static void hidl_str_set(GBinderHidlString *s, const char *cstr) {
    memset(s, 0, sizeof(*s));
    s->data.str = cstr;
    s->len = (guint32)strlen(cstr);
    s->owns_buffer = 0;
}

/* ---------- Minimal Protobuf + QMI SSC Wire Helpers ---------- */

#define SSC_QRTR_SERVICE     400u
#define SSC_SUID_LOOKUP_UID  0xababababababababULL
#define SSC_MSG_DISABLE      128u
#define SSC_MSG_SUID_REQ     512u
#define SSC_MSG_STD_CONFIG   513u
#define SSC_MSG_ON_CHANGE    514u
#define SSC_MSG_PROX_EVENT   769u
#define SSC_MSG_STD_EVENT    1025u

typedef struct {
    uint8_t buf[1024];
    size_t  len;
} PbWriter;

static void pb_varint(PbWriter *w, uint64_t v) {
    do {
        uint8_t b = (uint8_t)(v & 0x7fu);
        v >>= 7;
        if (v) b |= 0x80u;
        if (w->len < sizeof(w->buf)) w->buf[w->len++] = b;
    } while (v);
}

static void pb_tag(PbWriter *w, uint32_t field, uint32_t wt) {
    pb_varint(w, ((uint64_t)field << 3) | wt);
}

static void pb_u32(PbWriter *w, uint32_t field, uint32_t v) {
    pb_tag(w, field, 0);
    pb_varint(w, v);
}

static void pb_fixed32(PbWriter *w, uint32_t field, uint32_t v) {
    pb_tag(w, field, 5);
    if (w->len + 4 <= sizeof(w->buf)) {
        memcpy(w->buf + w->len, &v, 4);
        w->len += 4;
    }
}

static void pb_fixed64(PbWriter *w, uint32_t field, uint64_t v) {
    pb_tag(w, field, 1);
    if (w->len + 8 <= sizeof(w->buf)) {
        memcpy(w->buf + w->len, &v, 8);
        w->len += 8;
    }
}

static void pb_float(PbWriter *w, uint32_t field, float f) {
    pb_tag(w, field, 5);
    if (w->len + 4 <= sizeof(w->buf)) {
        memcpy(w->buf + w->len, &f, 4);
        w->len += 4;
    }
}

static void pb_bytes(PbWriter *w, uint32_t field, const void *d, size_t n) {
    pb_tag(w, field, 2);
    pb_varint(w, n);
    if (w->len + n <= sizeof(w->buf)) {
        memcpy(w->buf + w->len, d, n);
        w->len += n;
    }
}

typedef struct {
    const uint8_t *p;
    size_t         len;
    size_t         pos;
} PbReader;

static int pb_read_varint(PbReader *r, uint64_t *out) {
    uint64_t v = 0;
    int shift = 0;
    while (r->pos < r->len && shift < 64) {
        uint8_t b = r->p[r->pos++];
        v |= (uint64_t)(b & 0x7fu) << shift;
        if (!(b & 0x80u)) {
            *out = v;
            return 1;
        }
        shift += 7;
    }
    return 0;
}

static int pb_skip(PbReader *r, uint32_t wt) {
    uint64_t v = 0;
    if (wt == 0) return pb_read_varint(r, &v);
    if (wt == 1) {
        if (r->pos + 8 > r->len) return 0;
        r->pos += 8;
        return 1;
    }
    if (wt == 2) {
        if (!pb_read_varint(r, &v) || r->pos + v > r->len) return 0;
        r->pos += (size_t)v;
        return 1;
    }
    if (wt == 5) {
        if (r->pos + 4 > r->len) return 0;
        r->pos += 4;
        return 1;
    }
    return 0;
}

static void pb_parse_floats(const uint8_t *p, size_t len, float *out, int *cnt, int max) {
    PbReader r = { p, len, 0 };
    uint64_t tag = 0;
    *cnt = 0;
    while (pb_read_varint(&r, &tag)) {
        uint32_t fn = (uint32_t)(tag >> 3);
        uint32_t wt = (uint32_t)(tag & 7u);
        if (fn == 1 && wt == 5 && r.pos + 4 <= r.len) {
            if (*cnt < max) memcpy(&out[(*cnt)++], r.p + r.pos, 4);
            r.pos += 4;
        } else if (fn == 1 && wt == 2) {
            uint64_t pl = 0;
            if (!pb_read_varint(&r, &pl) || r.pos + pl > r.len) break;
            size_t end = r.pos + (size_t)pl;
            while (r.pos + 4 <= end) {
                if (*cnt < max) memcpy(&out[(*cnt)++], r.p + r.pos, 4);
                r.pos += 4;
            }
            r.pos = end;
        } else {
            if (!pb_skip(&r, wt)) break;
        }
    }
}

static int pb_parse_prox_near(const uint8_t *p, size_t len, int *near_out) {
    PbReader r = { p, len, 0 };
    uint64_t tag = 0;
    int found = 0;
    *near_out = 0;
    while (pb_read_varint(&r, &tag)) {
        uint32_t fn = (uint32_t)(tag >> 3);
        uint32_t wt = (uint32_t)(tag & 7u);
        if (fn == 1 && wt == 0) {
            uint64_t v = 0;
            if (!pb_read_varint(&r, &v)) break;
            *near_out = (v != 0) ? 1 : 0;
            found = 1;
        } else if (fn == 1 && wt == 5 && r.pos + 4 <= r.len) {
            float f = 0.0f;
            memcpy(&f, r.p + r.pos, 4);
            r.pos += 4;
            *near_out = (f > 0.5f) ? 1 : 0;
            found = 1;
        } else {
            if (!pb_skip(&r, wt)) break;
        }
    }
    return found;
}

/* ---------- Daemon State & Sensor Table ---------- */

enum {
    H_ACCEL        = 1,
    H_GYRO         = 2,
    H_GAME_RV      = 3,
    H_GRAVITY      = 4,
    H_LINEAR_ACCEL = 5,
    H_LIGHT        = 6,
    H_PROXIMITY    = 7,
    MAX_HANDLES    = 8,
};

typedef enum {
    SSC_STREAM_ACCEL = 0,
    SSC_STREAM_GYRO,
    SSC_STREAM_GAME_RV,
    SSC_STREAM_GRAVITY,
    SSC_STREAM_LIGHT,
    SSC_STREAM_PROX,
    SSC_STREAM_COUNT
} SscStreamId;

typedef struct {
    const char *ssc_name;
    uint64_t    uid_lo;
    uint64_t    uid_hi;
    bool        discovered;
    bool        on_change;
    bool        open;
    float       active_hz;
} SscStream;

typedef struct {
    int32_t     handle;
    SscStreamId stream;
    bool        available;
    bool        enabled;
    float       req_hz;
    HidlSensorInfo info;
} AndroidSensor;

#define EVENT_QUEUE_CAP 256

typedef struct {
    int                   qrtr_fd;
    uint32_t              ssc_node;
    uint32_t              ssc_port;
    uint16_t              qmi_txn;
    guint                 qrtr_watch_id;
    guint                 startup_timeout;
    guint                 freezer_watch;
    int                   freezer_fd;
    bool                  frozen;

    SscStream             streams[SSC_STREAM_COUNT];
    AndroidSensor         sensors[MAX_HANDLES]; /* indexed by handle 1..7 */
    HidlSensorInfo        sensor_list[MAX_HANDLES];
    guint                 sensor_list_count;

    HidlSensorEvent       queue[EVENT_QUEUE_CAP];
    size_t                q_head;
    size_t                q_tail;
    size_t                q_count;

    GBinderRemoteRequest *pending_poll;
    int32_t               pending_max;

    GBinderServiceManager *sm;
    GBinderLocalObject    *local_obj;
    gulong                 presence_id;
    GMainLoop             *loop;
} SensorDaemon;

static int64_t now_boottime_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

static float period_ns_to_odr(int64_t period_ns) {
    if (period_ns <= 0) return 208.0f;
    double hz = 1e9 / (double)period_ns;
    if (hz <= 30.0)  return 26.0f;
    if (hz <= 60.0)  return 52.0f;
    if (hz <= 120.0) return 104.0f;
    return 208.0f;
}

/*
 * Transform Qualcomm SSC sensor axes into Waydroid's ROTATION_0 landscape
 * coordinate frame (2944x1686):
 *   +X = right along landscape screen  = -Y_ssc
 *   +Y = up along landscape screen     = +X_ssc
 *   +Z = out of screen towards user    = +Z_ssc
 * Determinant = +1 (right-handed +90 deg Z rotation).
 */
static inline void ssc_to_waydroid_vec3(float sx, float sy, float sz,
                                        float *wx, float *wy, float *wz) {
    *wx = -sy;
    *wy =  sx;
    *wz =  sz;
}

static inline void ssc_to_waydroid_quat(float sx, float sy, float sz, float sw,
                                        float *wx, float *wy, float *wz, float *ww) {
    *wx = -sy;
    *wy =  sx;
    *wz =  sz;
    *ww =  sw;
}

/* ---------- QMI SSC Control Operations ---------- */

static void qmi_ssc_send_pb(SensorDaemon *d, const uint8_t *pb, size_t pb_len) {
    if (d->qrtr_fd < 0 || !d->ssc_node) return;
    uint8_t pkt[2048];
    if (pb_len + 20 > sizeof(pkt)) return;

    size_t pos = 7;
    /* TLV 0x01: protobuf payload (u16 length prefix + bytes) */
    pkt[pos++] = 0x01;
    uint16_t t1len = (uint16_t)(2 + pb_len);
    memcpy(pkt + pos, &t1len, 2);
    pos += 2;
    uint16_t plen = (uint16_t)pb_len;
    memcpy(pkt + pos, &plen, 2);
    pos += 2;
    memcpy(pkt + pos, pb, pb_len);
    pos += pb_len;

    /* TLV 0x10: report_type = 1 (LARGE) */
    pkt[pos++] = 0x10;
    uint16_t t2len = 1;
    memcpy(pkt + pos, &t2len, 2);
    pos += 2;
    pkt[pos++] = 1;

    /* QMI header */
    pkt[0] = 0x00; /* request */
    uint16_t txn = ++d->qmi_txn;
    if (txn == 0) txn = ++d->qmi_txn;
    uint16_t mid = 0x0020; /* QMI_SSC_CONTROL_REQ */
    uint16_t blen = (uint16_t)(pos - 7);
    memcpy(pkt + 1, &txn, 2);
    memcpy(pkt + 3, &mid, 2);
    memcpy(pkt + 5, &blen, 2);

    struct sockaddr_qrtr sq = {
        .sq_family = AF_QIPCRTR,
        .sq_node   = d->ssc_node,
        .sq_port   = d->ssc_port,
    };
    (void)sendto(d->qrtr_fd, pkt, pos, 0, (struct sockaddr *)&sq, sizeof(sq));
}

static void ssc_send_req(SensorDaemon *d, uint64_t lo, uint64_t hi,
                         uint32_t msg_id, const uint8_t *payload, size_t payload_len) {
    PbWriter uid = {0}, cfg = {0}, body = {0}, req = {0};
    pb_fixed64(&uid, 1, lo);
    pb_fixed64(&uid, 2, hi);
    pb_u32(&cfg, 1, 1); /* APPS */
    pb_u32(&cfg, 2, 0); /* WAKEUP */
    if (payload && payload_len) pb_bytes(&body, 2, payload, payload_len);

    pb_bytes(&req, 1, uid.buf, uid.len);
    pb_fixed32(&req, 2, msg_id);
    pb_bytes(&req, 3, cfg.buf, cfg.len);
    pb_bytes(&req, 4, body.buf, body.len);
    qmi_ssc_send_pb(d, req.buf, req.len);
}

static void ssc_sync_stream(SensorDaemon *d, SscStreamId sid) {
    SscStream *st = &d->streams[sid];
    if (!st->discovered) return;

    bool want_open = false;
    float max_hz = 26.0f;
    for (int h = 1; h < MAX_HANDLES; h++) {
        AndroidSensor *s = &d->sensors[h];
        if (!d->frozen && s->available && s->stream == sid && s->enabled) {
            want_open = true;
            if (s->req_hz > max_hz) max_hz = s->req_hz;
        }
    }

    if (want_open) {
        if (st->on_change) {
            if (!st->open) {
                ssc_send_req(d, st->uid_lo, st->uid_hi, SSC_MSG_ON_CHANGE, NULL, 0);
                st->open = true;
            }
        } else {
            if (!st->open || fabsf(st->active_hz - max_hz) > 0.5f) {
                PbWriter inner = {0};
                pb_float(&inner, 1, max_hz);
                ssc_send_req(d, st->uid_lo, st->uid_hi, SSC_MSG_STD_CONFIG,
                             inner.buf, inner.len);
                st->open = true;
                st->active_hz = max_hz;
            }
        }
    } else if (st->open) {
        ssc_send_req(d, st->uid_lo, st->uid_hi, SSC_MSG_DISABLE, NULL, 0);
        st->open = false;
        st->active_hz = 0.0f;
    }
}

/* The HAL runs outside the Android cgroup. Keep Android's requests intact
 * while releasing the hardware streams until the container thaws. */
static void set_frozen(SensorDaemon *d, bool frozen) {
    if (d->frozen == frozen) return;
    d->frozen = frozen;
    for (int sid = 0; sid < SSC_STREAM_COUNT; sid++)
        ssc_sync_stream(d, (SscStreamId)sid);
}

static gboolean freezer_changed(gint fd, GIOCondition cond, gpointer data) {
    SensorDaemon *d = data;
    char buf[512];
    ssize_t n;

    /* kernfs signals normal changes with POLLPRI | POLLERR. */
    if (!(cond & (G_IO_HUP | G_IO_NVAL))) {
        do {
            n = pread(fd, buf, sizeof(buf) - 1, 0);
        } while (n < 0 && errno == EINTR);
        if (n > 0) {
            buf[n] = '\0';
            if (d->freezer_watch && strstr(buf, "populated 0")) {
                g_main_loop_quit(d->loop);
                goto detach;
            }
            char *rest = buf, *line;
            while ((line = strsep(&rest, "\n"))) {
                if (!strcmp(line, "frozen 0") || !strcmp(line, "frozen 1")) {
                    set_frozen(d, line[7] == '1');
                    return G_SOURCE_CONTINUE;
                }
            }
        }
    }

    if (d->freezer_watch && (cond & G_IO_HUP))
        g_main_loop_quit(d->loop);
detach:
    close(fd);
    d->freezer_watch = 0;
    set_frozen(d, false);
    return G_SOURCE_REMOVE;
}

static void watch_freezer(SensorDaemon *d) {
    /* Waydroid launches us before creating its cgroup. Attach on activation. */
    if (d->freezer_watch) return;
    int fd = open("/sys/fs/cgroup/lxc.payload.waydroid/cgroup.events",
                  O_RDONLY | O_CLOEXEC);
    if (fd < 0 || !freezer_changed(fd, 0, d)) return;
    d->freezer_fd = fd;
    d->freezer_watch = g_unix_fd_add(fd, G_IO_PRI | G_IO_ERR | G_IO_HUP,
                                     freezer_changed, d);
}

/* ---------- Event Queue + Async HIDL poll() Completion ---------- */

static void complete_poll_reply(SensorDaemon *d, GBinderRemoteRequest *req, int32_t max_count) {
    GBinderLocalReply *reply = gbinder_local_object_new_reply(d->local_obj);
    GBinderWriter writer;
    gbinder_local_reply_init_writer(reply, &writer);
    gbinder_writer_append_int32(&writer, GBINDER_STATUS_OK);

    if (max_count <= 0) {
        gbinder_writer_append_int32(&writer, RESULT_BAD_VALUE);
        gbinder_writer_append_hidl_vec(&writer, NULL, 0, sizeof(HidlSensorEvent));
        gbinder_writer_append_struct_vec(&writer, NULL, 0, &sensor_info_type);
        gbinder_remote_request_complete(req, reply, 0);
        gbinder_local_reply_unref(reply);
        return;
    }

    size_t n = d->q_count;
    if (n > (size_t)max_count) n = (size_t)max_count;
    if (n > EVENT_QUEUE_CAP) n = EVENT_QUEUE_CAP;

    HidlSensorEvent batch[EVENT_QUEUE_CAP];
    for (size_t i = 0; i < n; i++) {
        batch[i] = d->queue[d->q_head];
        d->q_head = (d->q_head + 1) % EVENT_QUEUE_CAP;
        d->q_count--;
    }

    gbinder_writer_append_int32(&writer, RESULT_OK);
    gbinder_writer_append_hidl_vec(&writer, batch, (guint)n, sizeof(HidlSensorEvent));
    gbinder_writer_append_struct_vec(&writer, NULL, 0, &sensor_info_type);
    gbinder_remote_request_complete(req, reply, 0);
    gbinder_local_reply_unref(reply);
}

static void enqueue_event(SensorDaemon *d, const HidlSensorEvent *ev) {
    if (d->q_count == EVENT_QUEUE_CAP) {
        /* Drop oldest sample if consumer fell behind */
        d->q_head = (d->q_head + 1) % EVENT_QUEUE_CAP;
        d->q_count--;
    }
    d->queue[d->q_tail] = *ev;
    d->q_tail = (d->q_tail + 1) % EVENT_QUEUE_CAP;
    d->q_count++;

    if (d->pending_poll && d->q_count > 0) {
        GBinderRemoteRequest *req = d->pending_poll;
        int32_t max_c = d->pending_max;
        d->pending_poll = NULL;
        d->pending_max = 0;
        complete_poll_reply(d, req, max_c);
        gbinder_remote_request_unref(req);
    }
}

/* ---------- Incoming SSC Packet Handling ---------- */

static void handle_ssc_event(SensorDaemon *d, uint64_t ulo, uint64_t uhi,
                             uint32_t msg_id, const uint8_t *mp, size_t ml) {
    if (d->frozen) return;
    int64_t ts = now_boottime_ns();

    for (int sid = 0; sid < SSC_STREAM_COUNT; sid++) {
        SscStream *st = &d->streams[sid];
        if (!st->discovered || st->uid_lo != ulo || st->uid_hi != uhi) continue;

        if (sid == SSC_STREAM_ACCEL && msg_id == SSC_MSG_STD_EVENT) {
            if (!d->sensors[H_ACCEL].enabled) return;
            float v[4];
            int vc = 0;
            pb_parse_floats(mp, ml, v, &vc, 4);
            if (vc >= 3) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_ACCEL;
                ev.sensor_type = SENSOR_TYPE_ACCELEROMETER;
                ssc_to_waydroid_vec3(v[0], v[1], v[2], &ev.u.vec3.x, &ev.u.vec3.y, &ev.u.vec3.z);
                ev.u.vec3.status = SENSOR_STATUS_ACCURACY_HIGH;
                enqueue_event(d, &ev);
            }
            return;
        }

        if (sid == SSC_STREAM_GYRO && msg_id == SSC_MSG_STD_EVENT) {
            if (!d->sensors[H_GYRO].enabled) return;
            float v[4];
            int vc = 0;
            pb_parse_floats(mp, ml, v, &vc, 4);
            if (vc >= 3) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_GYRO;
                ev.sensor_type = SENSOR_TYPE_GYROSCOPE;
                ssc_to_waydroid_vec3(v[0], v[1], v[2], &ev.u.vec3.x, &ev.u.vec3.y, &ev.u.vec3.z);
                ev.u.vec3.status = SENSOR_STATUS_ACCURACY_HIGH;
                enqueue_event(d, &ev);
            }
            return;
        }

        if (sid == SSC_STREAM_GAME_RV && msg_id == SSC_MSG_STD_EVENT) {
            if (!d->sensors[H_GAME_RV].enabled) return;
            float v[5];
            int vc = 0;
            pb_parse_floats(mp, ml, v, &vc, 5);
            if (vc >= 4) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_GAME_RV;
                ev.sensor_type = SENSOR_TYPE_GAME_ROTATION_VECTOR;
                ssc_to_waydroid_quat(v[0], v[1], v[2], v[3],
                                     &ev.u.vec4.x, &ev.u.vec4.y, &ev.u.vec4.z, &ev.u.vec4.w);
                enqueue_event(d, &ev);
            }
            return;
        }

        if (sid == SSC_STREAM_GRAVITY && msg_id == SSC_MSG_STD_EVENT) {
            float v[6];
            int vc = 0;
            pb_parse_floats(mp, ml, v, &vc, 6);
            if (vc >= 3 && d->sensors[H_GRAVITY].enabled) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_GRAVITY;
                ev.sensor_type = SENSOR_TYPE_GRAVITY;
                ssc_to_waydroid_vec3(v[0], v[1], v[2], &ev.u.vec3.x, &ev.u.vec3.y, &ev.u.vec3.z);
                ev.u.vec3.status = SENSOR_STATUS_ACCURACY_HIGH;
                enqueue_event(d, &ev);
            }
            if (vc >= 6 && d->sensors[H_LINEAR_ACCEL].enabled) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_LINEAR_ACCEL;
                ev.sensor_type = SENSOR_TYPE_LINEAR_ACCELERATION;
                ssc_to_waydroid_vec3(v[3], v[4], v[5], &ev.u.vec3.x, &ev.u.vec3.y, &ev.u.vec3.z);
                ev.u.vec3.status = SENSOR_STATUS_ACCURACY_HIGH;
                enqueue_event(d, &ev);
            }
            return;
        }

        if (sid == SSC_STREAM_LIGHT && msg_id == SSC_MSG_STD_EVENT) {
            if (!d->sensors[H_LIGHT].enabled) return;
            float v[4];
            int vc = 0;
            pb_parse_floats(mp, ml, v, &vc, 4);
            if (vc >= 1) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_LIGHT;
                ev.sensor_type = SENSOR_TYPE_LIGHT;
                ev.u.scalar = v[0];
                enqueue_event(d, &ev);
            }
            return;
        }

        if (sid == SSC_STREAM_PROX && (msg_id == SSC_MSG_PROX_EVENT || msg_id == SSC_MSG_STD_EVENT)) {
            if (!d->sensors[H_PROXIMITY].enabled) return;
            int near = 0;
            if (pb_parse_prox_near(mp, ml, &near)) {
                HidlSensorEvent ev = {0};
                ev.timestamp = ts;
                ev.sensor_handle = H_PROXIMITY;
                ev.sensor_type = SENSOR_TYPE_PROXIMITY;
                ev.u.scalar = near ? 0.0f : 5.0f;
                enqueue_event(d, &ev);
            }
            return;
        }
    }
}

static void parse_ssc_indication(SensorDaemon *d, const uint8_t *buf, size_t n, bool discovery_mode) {
    if (n < 7 || buf[0] != 0x04) return; /* QMI indication only */
    size_t off = 7;
    while (off + 3 <= n) {
        uint8_t type = buf[off];
        uint16_t len = 0;
        memcpy(&len, buf + off + 1, 2);
        if (off + 3 + len > n) break;

        if (type == 0x02 && len >= 2) {
            uint16_t plen = 0;
            memcpy(&plen, buf + off + 3, 2);
            if ((size_t)plen + 2 <= len) {
                const uint8_t *pb = buf + off + 5;
                PbReader r = { pb, plen, 0 };
                uint64_t tag = 0, ulo = 0, uhi = 0;
                while (pb_read_varint(&r, &tag)) {
                    uint32_t fn = (uint32_t)(tag >> 3);
                    uint32_t wt = (uint32_t)(tag & 7u);
                    if (fn == 1 && wt == 2) {
                        uint64_t ul = 0;
                        if (!pb_read_varint(&r, &ul) || r.pos + ul > r.len) break;
                        PbReader ru = { r.p + r.pos, (size_t)ul, 0 };
                        r.pos += (size_t)ul;
                        uint64_t tu = 0;
                        while (pb_read_varint(&ru, &tu)) {
                            uint32_t fu = (uint32_t)(tu >> 3), wu = (uint32_t)(tu & 7u);
                            if (fu == 1 && wu == 1 && ru.pos + 8 <= ru.len) {
                                memcpy(&ulo, ru.p + ru.pos, 8); ru.pos += 8;
                            } else if (fu == 2 && wu == 1 && ru.pos + 8 <= ru.len) {
                                memcpy(&uhi, ru.p + ru.pos, 8); ru.pos += 8;
                            } else if (!pb_skip(&ru, wu)) break;
                        }
                    } else if (fn == 2 && wt == 2) {
                        uint64_t bl = 0;
                        if (!pb_read_varint(&r, &bl) || r.pos + bl > r.len) break;
                        PbReader rb = { r.p + r.pos, (size_t)bl, 0 };
                        r.pos += (size_t)bl;
                        uint32_t mid = 0;
                        const uint8_t *mp = NULL;
                        size_t ml = 0;
                        uint64_t tb = 0;
                        while (pb_read_varint(&rb, &tb)) {
                            uint32_t fb = (uint32_t)(tb >> 3), wb = (uint32_t)(tb & 7u);
                            if (fb == 1 && wb == 5 && rb.pos + 4 <= rb.len) {
                                memcpy(&mid, rb.p + rb.pos, 4); rb.pos += 4;
                            } else if (fb == 3 && wb == 2) {
                                uint64_t l = 0;
                                if (!pb_read_varint(&rb, &l) || rb.pos + l > rb.len) break;
                                mp = rb.p + rb.pos; ml = (size_t)l; rb.pos += (size_t)l;
                            } else if (!pb_skip(&rb, wb)) break;
                        }
                        if (!mp || !ml) continue;
                        if (discovery_mode && ulo == SSC_SUID_LOOKUP_UID && uhi == SSC_SUID_LOOKUP_UID) {
                            PbReader rm = { mp, ml, 0 };
                            char dtype[64] = "";
                            uint64_t slo = 0, shi = 0;
                            bool got_uid = false;
                            uint64_t t3 = 0;
                            while (pb_read_varint(&rm, &t3)) {
                                uint32_t f3 = (uint32_t)(t3 >> 3), w3 = (uint32_t)(t3 & 7u);
                                if (f3 == 1 && w3 == 2) {
                                    uint64_t sl = 0;
                                    if (!pb_read_varint(&rm, &sl) || rm.pos + sl > rm.len) break;
                                    size_t c = sl < sizeof(dtype) - 1 ? (size_t)sl : sizeof(dtype) - 1;
                                    memcpy(dtype, rm.p + rm.pos, c);
                                    dtype[c] = '\0';
                                    rm.pos += (size_t)sl;
                                } else if (f3 == 2 && w3 == 2) {
                                    uint64_t ul = 0;
                                    if (!pb_read_varint(&rm, &ul) || rm.pos + ul > rm.len) break;
                                    PbReader ru = { rm.p + rm.pos, (size_t)ul, 0 };
                                    rm.pos += (size_t)ul;
                                    if (!got_uid) {
                                        uint64_t t4 = 0;
                                        while (pb_read_varint(&ru, &t4)) {
                                            uint32_t f4 = (uint32_t)(t4 >> 3), w4 = (uint32_t)(t4 & 7u);
                                            if (f4 == 1 && w4 == 1 && ru.pos + 8 <= ru.len) {
                                                memcpy(&slo, ru.p + ru.pos, 8); ru.pos += 8;
                                            } else if (f4 == 2 && w4 == 1 && ru.pos + 8 <= ru.len) {
                                                memcpy(&shi, ru.p + ru.pos, 8); ru.pos += 8;
                                            } else if (!pb_skip(&ru, w4)) break;
                                        }
                                        if (slo || shi) got_uid = true;
                                    }
                                } else if (!pb_skip(&rm, w3)) break;
                            }
                            if (got_uid && dtype[0]) {
                                for (int sid = 0; sid < SSC_STREAM_COUNT; sid++) {
                                    if (strcmp(d->streams[sid].ssc_name, dtype) == 0 &&
                                        !d->streams[sid].discovered) {
                                        d->streams[sid].uid_lo = slo;
                                        d->streams[sid].uid_hi = shi;
                                        d->streams[sid].discovered = true;
                                    }
                                }
                            }
                        } else if (!discovery_mode) {
                            handle_ssc_event(d, ulo, uhi, mid, mp, ml);
                        }
                    } else if (!pb_skip(&r, wt)) break;
                }
            }
        }
        off += 3 + len;
    }
}

static gboolean on_qrtr_readable(gint fd, GIOCondition cond, gpointer user_data) {
    SensorDaemon *d = (SensorDaemon *)user_data;
    if (cond & (G_IO_ERR | G_IO_HUP)) return G_SOURCE_CONTINUE;

    uint8_t buf[65536];
    for (int iter = 0; iter < 32; iter++) {
        struct sockaddr_qrtr from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(fd, buf, sizeof(buf), MSG_DONTWAIT,
                             (struct sockaddr *)&from, &flen);
        if (n <= 0) break;
        if (from.sq_port == QRTR_PORT_CTRL) continue;
        parse_ssc_indication(d, buf, (size_t)n, false);
    }
    return G_SOURCE_CONTINUE;
}

static bool ssc_init_and_discover(SensorDaemon *d) {
    d->streams[SSC_STREAM_ACCEL]   = (SscStream){ .ssc_name = "accel",         .on_change = false };
    d->streams[SSC_STREAM_GYRO]    = (SscStream){ .ssc_name = "gyro",          .on_change = false };
    d->streams[SSC_STREAM_GAME_RV] = (SscStream){ .ssc_name = "game_rv",       .on_change = false };
    d->streams[SSC_STREAM_GRAVITY] = (SscStream){ .ssc_name = "gravity",       .on_change = false };
    d->streams[SSC_STREAM_LIGHT]   = (SscStream){ .ssc_name = "ambient_light", .on_change = true  };
    d->streams[SSC_STREAM_PROX]    = (SscStream){ .ssc_name = "proximity",     .on_change = true  };

    d->qrtr_fd = socket(AF_QIPCRTR, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (d->qrtr_fd < 0) {
        fprintf(stderr, "waydroid-sensord: socket(AF_QIPCRTR) failed: %s\n", strerror(errno));
        return false;
    }

    /* NEW_LOOKUP is handled by the local name service. Broadcasting it
     * waits on every remote endpoint's flow control and can block Android
     * startup before the sensor HAL is registered.
     */
    struct sockaddr_qrtr ns;
    socklen_t ns_len = sizeof(ns);
    if (getsockname(d->qrtr_fd, (struct sockaddr *)&ns, &ns_len) < 0) {
        fprintf(stderr, "waydroid-sensord: QRTR getsockname failed: %s\n", strerror(errno));
        return false;
    }
    if (ns_len != sizeof(ns) || ns.sq_family != AF_QIPCRTR || ns.sq_node == QRTR_NODE_BCAST) {
        fprintf(stderr, "waydroid-sensord: QRTR local name service address is invalid\n");
        return false;
    }
    ns.sq_port = QRTR_PORT_CTRL;
    struct qrtr_ctrl_pkt cp = {
        .cmd    = QRTR_TYPE_NEW_LOOKUP,
        .server = { .service = SSC_QRTR_SERVICE },
    };
    if (sendto(d->qrtr_fd, &cp, sizeof(cp), MSG_DONTWAIT, (struct sockaddr *)&ns, ns_len) < 0) {
        fprintf(stderr, "waydroid-sensord: QRTR lookup sendto failed: %s\n", strerror(errno));
        return false;
    }

    uint8_t buf[65536];
    struct pollfd pfd = { .fd = d->qrtr_fd, .events = POLLIN };
    int64_t deadline = g_get_monotonic_time() + 3000000LL; /* 3s max wait for SSC */
    while (g_get_monotonic_time() < deadline && !d->ssc_node) {
        int rem_ms = (int)((deadline - g_get_monotonic_time()) / 1000LL);
        if (rem_ms < 10) rem_ms = 10;
        if (poll(&pfd, 1, rem_ms) <= 0) break;
        struct sockaddr_qrtr from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(d->qrtr_fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
        if (n >= (ssize_t)sizeof(cp) && from.sq_port == QRTR_PORT_CTRL) {
            memcpy(&cp, buf, sizeof(cp));
            if (cp.cmd == QRTR_TYPE_NEW_SERVER && cp.server.service == SSC_QRTR_SERVICE) {
                d->ssc_node = cp.server.node;
                d->ssc_port = cp.server.port;
            }
        }
    }
    if (!d->ssc_node) {
        fprintf(stderr, "waydroid-sensord: Qualcomm SSC QRTR service 400 not found\n");
        return false;
    }

    for (int sid = 0; sid < SSC_STREAM_COUNT; sid++) {
        PbWriter inner = {0};
        pb_bytes(&inner, 1, d->streams[sid].ssc_name, strlen(d->streams[sid].ssc_name));
        ssc_send_req(d, SSC_SUID_LOOKUP_UID, SSC_SUID_LOOKUP_UID,
                     SSC_MSG_SUID_REQ, inner.buf, inner.len);
    }

    int64_t disc_end = g_get_monotonic_time() + 600000LL; /* 600ms discovery window */
    while (g_get_monotonic_time() < disc_end) {
        int all_found = 1;
        for (int sid = 0; sid < SSC_STREAM_COUNT; sid++) {
            if (!d->streams[sid].discovered) { all_found = 0; break; }
        }
        if (all_found) break;
        int rem_ms = (int)((disc_end - g_get_monotonic_time()) / 1000LL);
        if (rem_ms < 10) rem_ms = 10;
        if (poll(&pfd, 1, rem_ms) <= 0) break;
        struct sockaddr_qrtr from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(d->qrtr_fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
        if (n > 0 && from.sq_port != QRTR_PORT_CTRL) {
            parse_ssc_indication(d, buf, (size_t)n, true);
        }
    }

    int flags = fcntl(d->qrtr_fd, F_GETFL, 0);
    if (flags >= 0) (void)fcntl(d->qrtr_fd, F_SETFL, flags | O_NONBLOCK);

    return true;
}

static void register_android_sensor(SensorDaemon *d, int32_t handle, SscStreamId sid,
                                    const char *name, const char *vendor, int32_t type,
                                    const char *type_str, float max_range, float resolution,
                                    float power, int32_t min_delay, int32_t max_delay,
                                    uint32_t flags) {
    if (!d->streams[sid].discovered || handle <= 0 || handle >= MAX_HANDLES) return;
    AndroidSensor *s = &d->sensors[handle];
    memset(s, 0, sizeof(*s));
    s->handle = handle;
    s->stream = sid;
    s->available = true;
    s->enabled = false;
    s->req_hz = 52.0f;

    HidlSensorInfo *inf = &s->info;
    inf->sensor_handle = handle;
    hidl_str_set(&inf->name, name);
    hidl_str_set(&inf->vendor, vendor);
    inf->version = 1;
    inf->type = type;
    hidl_str_set(&inf->type_as_string, type_str);
    inf->max_range = max_range;
    inf->resolution = resolution;
    inf->power = power;
    inf->min_delay = min_delay;
    inf->fifo_reserved_event_count = 0;
    inf->fifo_max_event_count = 0;
    hidl_str_set(&inf->required_permission, "");
    inf->max_delay = max_delay;
    inf->flags = flags;

    d->sensor_list[d->sensor_list_count++] = *inf;
}

static void populate_sensors(SensorDaemon *d) {
    d->sensor_list_count = 0;
    register_android_sensor(d, H_ACCEL, SSC_STREAM_ACCEL,
        "lsm6dso Accelerometer", "STMicro", SENSOR_TYPE_ACCELEROMETER,
        "android.sensor.accelerometer", 78.4532f, 0.002395f, 0.25f,
        4800, 38500, SENSOR_FLAG_CONTINUOUS_MODE);
    register_android_sensor(d, H_GYRO, SSC_STREAM_GYRO,
        "lsm6dso Gyroscope", "STMicro", SENSOR_TYPE_GYROSCOPE,
        "android.sensor.gyroscope", 34.9066f, 0.001065f, 0.55f,
        4800, 38500, SENSOR_FLAG_CONTINUOUS_MODE);
    register_android_sensor(d, H_GAME_RV, SSC_STREAM_GAME_RV,
        "SSC Game Rotation Vector", "Qualcomm", SENSOR_TYPE_GAME_ROTATION_VECTOR,
        "android.sensor.game_rotation_vector", 1.0f, 0.0001f, 0.80f,
        5000, 40000, SENSOR_FLAG_CONTINUOUS_MODE);
    register_android_sensor(d, H_GRAVITY, SSC_STREAM_GRAVITY,
        "SSC Gravity", "Qualcomm", SENSOR_TYPE_GRAVITY,
        "android.sensor.gravity", 19.6133f, 0.001f, 0.80f,
        5000, 40000, SENSOR_FLAG_CONTINUOUS_MODE);
    register_android_sensor(d, H_LINEAR_ACCEL, SSC_STREAM_GRAVITY,
        "SSC Linear Acceleration", "Qualcomm", SENSOR_TYPE_LINEAR_ACCELERATION,
        "android.sensor.linear_acceleration", 78.4532f, 0.002395f, 0.80f,
        5000, 40000, SENSOR_FLAG_CONTINUOUS_MODE);
    register_android_sensor(d, H_LIGHT, SSC_STREAM_LIGHT,
        "tcs3408 Ambient Light", "ams AG", SENSOR_TYPE_LIGHT,
        "android.sensor.light", 65535.0f, 1.0f, 0.15f,
        0, 0, SENSOR_FLAG_ON_CHANGE_MODE);
    register_android_sensor(d, H_PROXIMITY, SSC_STREAM_PROX,
        "ads610x0 Proximity", "adaps_tof", SENSOR_TYPE_PROXIMITY,
        "android.sensor.proximity", 5.0f, 1.0f, 0.50f,
        0, 0, SENSOR_FLAG_ON_CHANGE_MODE | SENSOR_FLAG_WAKE_UP);
}

/* ---------- HIDL ISensors@1.0 Binder Transaction Handler ---------- */

static GBinderLocalReply *isensors_tx(GBinderLocalObject *obj,
                                      GBinderRemoteRequest *req,
                                      guint code, guint flags,
                                      int *status, void *user_data) {
    SensorDaemon *d = (SensorDaemon *)user_data;
    (void)flags;

    const char *iface = gbinder_remote_request_interface(req);
    if (!iface || strcmp(iface, ISENSORS_IFACE) != 0) {
        *status = GBINDER_STATUS_FAILED;
        return NULL;
    }

    *status = GBINDER_STATUS_OK;
    GBinderReader reader;
    gbinder_remote_request_init_reader(req, &reader);

    switch (code) {
    case TX_GET_SENSORS_LIST: {
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        GBinderWriter writer;
        gbinder_local_reply_init_writer(reply, &writer);
        gbinder_writer_append_int32(&writer, GBINDER_STATUS_OK);
        gbinder_writer_append_struct_vec(&writer, d->sensor_list,
                                         d->sensor_list_count, &sensor_info_type);
        return reply;
    }

    case TX_SET_OPERATION_MODE: {
        gint32 mode = 0;
        gbinder_reader_read_int32(&reader, &mode);
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, mode == 0 ? RESULT_OK : RESULT_INVALID_OPERATION);
        return reply;
    }

    case TX_ACTIVATE: {
        gint32 handle = 0;
        gboolean enabled = FALSE;
        int32_t res = RESULT_BAD_VALUE;
        if (gbinder_reader_read_int32(&reader, &handle) &&
            gbinder_reader_read_bool(&reader, &enabled) &&
            handle > 0 && handle < MAX_HANDLES && d->sensors[handle].available) {
            if (enabled) watch_freezer(d);
            d->sensors[handle].enabled = enabled ? true : false;
            ssc_sync_stream(d, d->sensors[handle].stream);
            res = RESULT_OK;
        }
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, res);
        return reply;
    }

    case TX_POLL: {
        gint32 max_count = 0;
        gbinder_reader_read_int32(&reader, &max_count);
        if (max_count <= 0 || d->q_count > 0) {
            GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
            GBinderWriter writer;
            gbinder_local_reply_init_writer(reply, &writer);
            gbinder_writer_append_int32(&writer, GBINDER_STATUS_OK);
            if (max_count <= 0) {
                gbinder_writer_append_int32(&writer, RESULT_BAD_VALUE);
                gbinder_writer_append_hidl_vec(&writer, NULL, 0, sizeof(HidlSensorEvent));
            } else {
                size_t n = d->q_count < (size_t)max_count ? d->q_count : (size_t)max_count;
                HidlSensorEvent batch[EVENT_QUEUE_CAP];
                for (size_t i = 0; i < n; i++) {
                    batch[i] = d->queue[d->q_head];
                    d->q_head = (d->q_head + 1) % EVENT_QUEUE_CAP;
                    d->q_count--;
                }
                gbinder_writer_append_int32(&writer, RESULT_OK);
                gbinder_writer_append_hidl_vec(&writer, batch, (guint)n, sizeof(HidlSensorEvent));
            }
            gbinder_writer_append_struct_vec(&writer, NULL, 0, &sensor_info_type);
            return reply;
        }
        /* Defer reply asynchronously until an SSC event or flush arrives */
        if (d->pending_poll) {
            /* Unblock any stale poll waiter cleanly */
            GBinderRemoteRequest *old = d->pending_poll;
            d->pending_poll = NULL;
            complete_poll_reply(d, old, 0);
            gbinder_remote_request_unref(old);
        }
        gbinder_remote_request_block(req);
        d->pending_poll = gbinder_remote_request_ref(req);
        d->pending_max = max_count;
        return NULL;
    }

    case TX_BATCH: {
        gint32 handle = 0;
        gint64 period_ns = 0, latency_ns = 0;
        int32_t res = RESULT_BAD_VALUE;
        if (gbinder_reader_read_int32(&reader, &handle) &&
            gbinder_reader_read_int64(&reader, &period_ns) &&
            gbinder_reader_read_int64(&reader, &latency_ns) &&
            handle > 0 && handle < MAX_HANDLES && d->sensors[handle].available) {
            d->sensors[handle].req_hz = period_ns_to_odr(period_ns);
            if (d->sensors[handle].enabled) {
                ssc_sync_stream(d, d->sensors[handle].stream);
            }
            res = RESULT_OK;
        }
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, res);
        return reply;
    }

    case TX_FLUSH: {
        gint32 handle = 0;
        int32_t res = RESULT_BAD_VALUE;
        if (gbinder_reader_read_int32(&reader, &handle) &&
            handle > 0 && handle < MAX_HANDLES && d->sensors[handle].available) {
            HidlSensorEvent ev = {0};
            ev.timestamp = 0;
            ev.sensor_handle = handle;
            ev.sensor_type = SENSOR_TYPE_META_DATA;
            ev.u.meta.what = META_DATA_FLUSH_COMPLETE;
            enqueue_event(d, &ev);
            res = RESULT_OK;
        }
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, res);
        return reply;
    }

    case TX_INJECT_SENSOR_DATA:
    case TX_UNREGISTER_DIRECT_CHAN: {
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, RESULT_INVALID_OPERATION);
        return reply;
    }

    case TX_REGISTER_DIRECT_CHANNEL: {
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, RESULT_INVALID_OPERATION);
        gbinder_local_reply_append_int32(reply, -1);
        return reply;
    }

    case TX_CONFIG_DIRECT_REPORT: {
        GBinderLocalReply *reply = gbinder_local_object_new_reply(obj);
        gbinder_local_reply_append_int32(reply, GBINDER_STATUS_OK);
        gbinder_local_reply_append_int32(reply, RESULT_INVALID_OPERATION);
        gbinder_local_reply_append_int32(reply, 0);
        return reply;
    }

    default:
        *status = GBINDER_STATUS_FAILED;
        return NULL;
    }
}

static void register_hal_service(SensorDaemon *d) {
    if (!gbinder_servicemanager_is_present(d->sm)) return;
    int st = gbinder_servicemanager_add_service_sync(d->sm, ISENSORS_NAME, d->local_obj);
    if (st == GBINDER_STATUS_OK) {
        if (d->startup_timeout) {
            g_source_remove(d->startup_timeout);
            d->startup_timeout = 0;
        }
        watch_freezer(d);
        fprintf(stderr, "waydroid-sensord: registered %s/%s (%u SSC sensors)\n",
                ISENSORS_IFACE, ISENSORS_NAME, d->sensor_list_count);
    } else {
        fprintf(stderr, "waydroid-sensord: add_service failed (%d)\n", st);
    }
}

static gboolean on_signal(gpointer user_data);

static void on_sm_presence(GBinderServiceManager *sm, void *user_data) {
    SensorDaemon *d = (SensorDaemon *)user_data;
    if (gbinder_servicemanager_is_present(sm)) {
        register_hal_service(d);
    } else if (!d->startup_timeout) {
        /* Allow hwservicemanager to restart within a live container. */
        d->startup_timeout = g_timeout_add_seconds(30, on_signal, d);
    }
}

static gboolean on_signal(gpointer user_data) {
    SensorDaemon *d = (SensorDaemon *)user_data;
    if (d->loop) g_main_loop_quit(d->loop);
    return G_SOURCE_REMOVE;
}

/* Binder copies the caller's nice value onto the handler thread.
 * RLIMIT_NICE of 0 cannot name any legal nice, so the kernel logs
 * "RLIMIT_NICE not set" on every transaction. 40 is Android's value
 * and allows the full -20..19 range. */
static void allow_binder_nice(void) {
    struct rlimit lim = { .rlim_cur = 40, .rlim_max = 40 };
    if (setrlimit(RLIMIT_NICE, &lim) != 0 && errno != EPERM)
        fprintf(stderr, "waydroid-sensord: RLIMIT_NICE: %s\n", strerror(errno));
}

int main(int argc, char **argv) {
    const char *binder_dev = (argc >= 2 && argv[1][0]) ? argv[1] : "/dev/anbox-hwbinder";

    /* The container manager starts a new helper on each launch. Keep
     * the lock until process exit, including during Binder teardown. */
    int lock_fd = open("/run/waydroid-sensord.lock",
                       O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock_fd < 0 || flock(lock_fd, LOCK_EX | LOCK_NB) < 0) {
        if (lock_fd >= 0 && errno == EWOULDBLOCK) return 0;
        perror("waydroid-sensord: lock");
        return 1;
    }
    allow_binder_nice();

    SensorDaemon d;
    memset(&d, 0, sizeof(d));
    d.qrtr_fd = -1;

    if (!ssc_init_and_discover(&d)) {
        return 1;
    }
    populate_sensors(&d);
    if (d.sensor_list_count == 0) {
        fprintf(stderr, "waydroid-sensord: no SSC sensors discovered\n");
        close(d.qrtr_fd);
        return 1;
    }

    /* Wait for binder device node if container is still bringing up binderfs */
    for (int i = 0; i < 100 && access(binder_dev, R_OK | W_OK) != 0; i++) {
        usleep(100000);
    }

    d.sm = gbinder_servicemanager_new2(binder_dev, "hidl", "hidl");
    if (!d.sm) {
        fprintf(stderr, "waydroid-sensord: failed to open hwservicemanager on %s\n", binder_dev);
        close(d.qrtr_fd);
        return 1;
    }

    d.local_obj = gbinder_servicemanager_new_local_object(d.sm, ISENSORS_IFACE, isensors_tx, &d);
    if (!d.local_obj) {
        fprintf(stderr, "waydroid-sensord: failed to create local ISensors object\n");
        gbinder_servicemanager_unref(d.sm);
        close(d.qrtr_fd);
        return 1;
    }

    d.loop = g_main_loop_new(NULL, FALSE);
    d.qrtr_watch_id = g_unix_fd_add(d.qrtr_fd, G_IO_IN | G_IO_ERR | G_IO_HUP,
                                    on_qrtr_readable, &d);
    g_unix_signal_add(SIGINT, on_signal, &d);
    g_unix_signal_add(SIGTERM, on_signal, &d);

    /* Bound retries when container startup fails before Binder is ready. */
    d.startup_timeout = g_timeout_add_seconds(90, on_signal, &d);
    d.presence_id = gbinder_servicemanager_add_presence_handler(d.sm, on_sm_presence, &d);
    if (gbinder_servicemanager_is_present(d.sm)) {
        register_hal_service(&d);
    }

    g_main_loop_run(d.loop);
    if (d.freezer_watch) {
        g_source_remove(d.freezer_watch);
        close(d.freezer_fd);
    }

    /* Clean shutdown: disable all open SSC sensors */
    for (int h = 1; h < MAX_HANDLES; h++) d.sensors[h].enabled = false;
    for (int sid = 0; sid < SSC_STREAM_COUNT; sid++) ssc_sync_stream(&d, (SscStreamId)sid);

    if (d.pending_poll) {
        gbinder_remote_request_unref(d.pending_poll);
        d.pending_poll = NULL;
    }
    if (d.qrtr_watch_id) g_source_remove(d.qrtr_watch_id);
    if (d.presence_id) gbinder_servicemanager_remove_handler(d.sm, d.presence_id);
    gbinder_local_object_unref(d.local_obj);
    gbinder_servicemanager_unref(d.sm);
    g_main_loop_unref(d.loop);
    if (d.qrtr_fd >= 0) close(d.qrtr_fd);
    return 0;
}
