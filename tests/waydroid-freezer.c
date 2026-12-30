// SPDX-License-Identifier: GPL-2.0-only
// Build with the same flags as waydroid-sensord. No Binder or QRTR device needed.
#define main sensord_main
#include "../common/lapis-sensor-proxy/waydroid-sensord.c"
#undef main

static gboolean notify_state(SensorDaemon *d, int fd, const char *events) {
    g_assert_cmpint(ftruncate(fd, 0), ==, 0);
    g_assert_cmpint(pwrite(fd, events, strlen(events), 0), ==, (ssize_t)strlen(events));
    return freezer_changed(fd, G_IO_PRI | G_IO_ERR, d);
}

int main(void) {
    SensorDaemon d = { .qrtr_fd = -1 };
    SscStream *st = &d.streams[SSC_STREAM_ACCEL];
    st->discovered = true;
    AndroidSensor *s = &d.sensors[H_ACCEL];
    *s = (AndroidSensor){ .available = true, .enabled = true,
                          .stream = SSC_STREAM_ACCEL, .req_hz = 104 };
    char *path = NULL;
    int fd = g_file_open_tmp("lapis-events-XXXXXX", &path, NULL);
    g_assert_cmpint(fd, >=, 0);
    unlink(path);
    g_free(path);

    ssc_sync_stream(&d, s->stream);
    g_assert_true(st->open);
    g_assert_true(notify_state(&d, fd, "populated 1\nfrozen 1\n"));
    g_assert_false(st->open);
    g_assert_true(s->enabled);
    g_assert_cmpfloat(s->req_hz, ==, 104);
    s->req_hz = 208;
    ssc_sync_stream(&d, s->stream);
    g_assert_false(st->open);
    g_assert_true(notify_state(&d, fd, "frozen 0\npopulated 1\n"));
    g_assert_true(st->open);
    g_assert_cmpfloat(st->active_hz, ==, 208);

    g_assert_true(notify_state(&d, fd, "frozen 1\n"));
    s->enabled = false;
    g_assert_true(notify_state(&d, fd, "frozen 0\n"));
    g_assert_false(st->open);
    s->enabled = true;
    g_assert_true(notify_state(&d, fd, "frozen 1\n"));
    g_assert_false(notify_state(&d, fd, "populated 1\n"));
    g_assert_true(st->open);
    fd = g_file_open_tmp("lapis-stop-XXXXXX", &path, NULL);
    g_assert_cmpint(fd, >=, 0);
    unlink(path);
    g_free(path);
    d.loop = g_main_loop_new(NULL, TRUE);
    d.freezer_watch = 1;
    g_assert_false(notify_state(&d, fd, "frozen 0\npopulated 0\n"));
    g_assert_false(g_main_loop_is_running(d.loop));
    g_assert_cmpuint(d.freezer_watch, ==, 0);
    g_main_loop_unref(d.loop);
    return 0;
}
