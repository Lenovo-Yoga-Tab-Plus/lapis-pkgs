// SPDX-License-Identifier: GPL-3.0-or-later
/* Read raw SSC axes without claiming any of the desktop sensor proxy's sensors. */
#include <libssc-sensor-gyroscope.h>
#include <stdio.h>

static unsigned int samples;

static void measurement(SSCSensorGyroscope *gyro G_GNUC_UNUSED,
                        float x, float y, float z, gpointer data G_GNUC_UNUSED)
{
    printf("%" G_GINT64_FORMAT " %.7g %.7g %.7g\n", g_get_monotonic_time(), x, y, z);
    samples++;
}

static gboolean stop(gpointer loop)
{
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

int main(void)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GMainLoop) loop = g_main_loop_new(NULL, FALSE);
    g_autoptr(SSCSensorGyroscope) gyro = ssc_sensor_gyroscope_new_sync(NULL, &error);

    if (!gyro)
        goto failed;
    g_signal_connect(gyro, "measurement", G_CALLBACK(measurement), NULL);
    if (!ssc_sensor_gyroscope_open_sync(gyro, NULL, &error))
        goto failed;
    g_timeout_add(1500, stop, loop);
    g_main_loop_run(loop);
    if (!ssc_sensor_gyroscope_close_sync(gyro, NULL, &error))
        goto failed;
    if (samples)
        return 0;
    g_printerr("No gyro measurements received\n");
    return 1;

failed:
    g_printerr("Gyroscope unavailable: %s\n", error ? error->message : "unknown error");
    return 1;
}
