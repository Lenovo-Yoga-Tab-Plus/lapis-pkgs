/* SPDX-License-Identifier: LGPL-2.1-or-later */
#define FP_COMPONENT "lapis"
#include "drivers_api.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LAPIS_NR_ENROLL_STAGES 20
#define LAPIS_DEFAULT_GID      1000

struct _FpiDeviceLapis
{
  FpDevice          parent;
  GSubprocess      *proc;
  GDataInputStream *stdout_stream;
  GPtrArray        *list_prints;
  gint              enroll_stage;
  guint32           saved_gid;
  guint32           saved_fid;
  gboolean          saved_ok;
  gboolean          duplicate_finger;
  guint32           match_gid;
  guint32           match_fid;
  gboolean          got_match;
  gboolean          got_no_match;
};

G_DECLARE_FINAL_TYPE (FpiDeviceLapis, fpi_device_lapis, FPI, DEVICE_LAPIS, FpDevice)
G_DEFINE_TYPE (FpiDeviceLapis, fpi_device_lapis, FP_TYPE_DEVICE)

static const FpIdEntry ids[] = {
  { .udev_types = FPI_DEVICE_UDEV_SUBTYPE_GOODIX_TEE },
  { .udev_types = 0 }
};

static gchar *
lapis_helper_path (const gchar *name)
{
  g_autofree gchar *pkg_path = g_build_filename ("/usr/lib/lapis-fingerprint/bin", name, NULL);

  if (g_file_test (pkg_path, G_FILE_TEST_IS_EXECUTABLE))
    return g_steal_pointer (&pkg_path);

  return g_build_filename ("/opt/minkipc/bin", name, NULL);
}

static void
lapis_fill_print (FpPrint *print, guint32 gid, guint32 fid)
{
  GVariant *data = g_variant_new ("(uu)", gid, fid);

  fpi_print_set_type (print, FPI_PRINT_RAW);
  fpi_print_set_device_stored (print, TRUE);
  g_object_set (print, "fpi-data", data, NULL);
}

static gboolean
lapis_extract_print (FpPrint *print, guint32 *gid, guint32 *fid)
{
  g_autoptr(GVariant) data = NULL;

  if (!print)
    return FALSE;
  g_object_get (print, "fpi-data", &data, NULL);
  if (!data || !g_variant_is_of_type (data, G_VARIANT_TYPE ("(uu)")))
    return FALSE;
  g_variant_get (data, "(uu)", gid, fid);
  return *fid != 0;
}

static void
lapis_reset_session_state (FpiDeviceLapis *self)
{
  g_clear_object (&self->stdout_stream);
  g_clear_object (&self->proc);
  g_clear_pointer (&self->list_prints, g_ptr_array_unref);
  self->enroll_stage = 0;
  self->saved_gid = 0;
  self->saved_fid = 0;
  self->saved_ok = FALSE;
  self->duplicate_finger = FALSE;
  self->match_gid = 0;
  self->match_fid = 0;
  self->got_match = FALSE;
  self->got_no_match = FALSE;
}

static void
lapis_open (FpDevice *device)
{
  GError *error = NULL;

  if (access ("/dev/goodix_fp", R_OK | W_OK) != 0)
    error = g_error_new (G_IO_ERROR, g_io_error_from_errno (errno),
                         "Cannot access Goodix sensor: %s", g_strerror (errno));
  fpi_device_open_complete (device, error);
}

static void
lapis_close (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);

  lapis_reset_session_state (self);
  fpi_device_close_complete (device, NULL);
}

static void
lapis_cancel (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);

  if (self->proc)
    g_subprocess_send_signal (self->proc, SIGTERM);
}

static void
lapis_handle_line (FpiDeviceLapis *self, const gchar *line)
{
  FpDevice *device = FP_DEVICE (self);
  FpiDeviceAction action = fpi_device_get_current_action (device);
  guint gid = 0, fid = 0, rem = 0, progress = 0, idx = 0, status = 0, tr = 0;
  gint r = 0;

  fp_dbg ("%s", line);

  if (action == FPI_DEVICE_ACTION_ENROLL || action == FPI_DEVICE_ACTION_IDENTIFY)
    {
      if (strstr (line, "waiting ") && strstr (line, "for netlink IRQ events"))
        fpi_device_report_finger_status (device, FP_FINGER_STATUS_NEEDED);
      else if (strstr (line, "irq prepare ") && strstr (line, "flags=0x00000002"))
        fpi_device_report_finger_status (device,
                                         FP_FINGER_STATUS_NEEDED | FP_FINGER_STATUS_PRESENT);
      else if (strstr (line, "irq prepare ") && strstr (line, "flags=0x00000004"))
        fpi_device_report_finger_status (device, FP_FINGER_STATUS_NEEDED);
    }

  if (action == FPI_DEVICE_ACTION_ENROLL)
    {
      if (strstr (line, "ENROLL_PROGRESS ") &&
          sscanf (line, "gf_probe: ENROLL_PROGRESS gid=%u fid=%u rem=%u progress=%u",
                  &gid, &fid, &rem, &progress) == 4 &&
          fid != 0)
        {
          gint stage = LAPIS_NR_ENROLL_STAGES - (gint) rem;
          stage = CLAMP (stage, 1, LAPIS_NR_ENROLL_STAGES - 1);
          if (stage > self->enroll_stage)
            self->enroll_stage = stage;
          fpi_device_enroll_progress (device, self->enroll_stage, NULL, NULL);
        }
      else if (strstr (line, "SAVE(1012) ") &&
               sscanf (line, "gf_probe: SAVE(1012) gid=%u fid=%u r=%d status=%u ret=%u",
                       &gid, &fid, &r, &status, &tr) == 5 &&
               r == 0 && status == 0 && tr == 0 && fid != 0)
        {
          self->saved_gid = gid;
          self->saved_fid = fid;
          self->saved_ok = TRUE;
          self->enroll_stage = LAPIS_NR_ENROLL_STAGES;
          fpi_device_enroll_progress (device, LAPIS_NR_ENROLL_STAGES, NULL, NULL);
        }
      else if (strstr (line, "ENROLL_DUPLICATE_FINGER"))
        {
          self->duplicate_finger = TRUE;
        }
      else if (strstr (line, "irq capture ") &&
               sscanf (line, "gf_probe: irq capture req_step=%*u r=%d status=%u",
                       &r, &status) == 2 &&
               r == 0 && status != 0)
        {
          if (status == 1045)
            fpi_device_enroll_progress (device, self->enroll_stage, NULL,
                                        fpi_device_retry_new (FP_DEVICE_RETRY_TOO_SHORT));
          else if (status == 1094)
            fpi_device_enroll_progress (device, self->enroll_stage, NULL,
                                        fpi_device_retry_new (FP_DEVICE_RETRY_CENTER_FINGER));
          else if (status == 1011 || status == 1060 || status == 1012)
            fpi_device_enroll_progress (device, self->enroll_stage, NULL,
                                        fpi_device_retry_new (FP_DEVICE_RETRY_GENERAL));
        }
    }
  else if (action == FPI_DEVICE_ACTION_IDENTIFY)
    {
      if (strstr (line, "AUTH_MATCH ") &&
          sscanf (line, "gf_probe: AUTH_MATCH gid=%u fid=%u", &gid, &fid) == 2 &&
          fid != 0)
        {
          self->match_gid = gid;
          self->match_fid = fid;
          self->got_match = TRUE;
        }
      else if (strstr (line, "AUTH_NO_MATCH "))
        {
          self->got_no_match = TRUE;
        }
    }
  else if (action == FPI_DEVICE_ACTION_LIST && self->list_prints)
    {
      const char *bracket = strchr (line, '[');

      if (bracket &&
          sscanf (bracket, "[%u] gid=%u fid=%u", &idx, &gid, &fid) == 3 &&
          fid != 0)
        {
          FpPrint *print = fp_print_new (device);
          lapis_fill_print (print, gid, fid);
          g_ptr_array_add (self->list_prints, g_object_ref_sink (print));
        }
    }
}

static void
lapis_finish_action (FpiDeviceLapis *self, gint exit_code, GError *wait_err)
{
  FpDevice *device = FP_DEVICE (self);
  FpiDeviceAction action = fpi_device_get_current_action (device);
  GCancellable *cancel = fpi_device_get_cancellable (device);
  GError *cancel_err = NULL;
  gboolean is_cancelled = (cancel && g_cancellable_set_error_if_cancelled (cancel, &cancel_err));

  if (wait_err)
    g_clear_error (&wait_err);

  switch (action)
    {
    case FPI_DEVICE_ACTION_ENROLL:
      if (is_cancelled)
        {
          lapis_reset_session_state (self);
          fpi_device_enroll_complete (device, NULL, cancel_err);
        }
      else if (self->duplicate_finger || exit_code == 11)
        {
          lapis_reset_session_state (self);
          fpi_device_enroll_complete (device, NULL,
                                      fpi_device_error_new (FP_DEVICE_ERROR_DATA_DUPLICATE));
        }
      else if (exit_code == 0 && self->saved_ok && self->saved_fid != 0)
        {
          FpPrint *print = NULL;
          guint32 gid = self->saved_gid;
          guint32 fid = self->saved_fid;

          fpi_device_get_enroll_data (device, &print);
          lapis_fill_print (print, gid, fid);
          lapis_reset_session_state (self);
          fpi_device_enroll_complete (device, g_object_ref (print), NULL);
        }
      else
        {
          lapis_reset_session_state (self);
          fpi_device_enroll_complete (device, NULL,
                                      fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                                "Goodix TEE enrollment failed (exit=%d)",
                                                                exit_code));
        }
      break;

    case FPI_DEVICE_ACTION_IDENTIFY:
      if (is_cancelled)
        {
          lapis_reset_session_state (self);
          fpi_device_identify_complete (device, cancel_err);
        }
      else if (exit_code == 0 && self->got_match && self->match_fid != 0)
        {
          GPtrArray *prints = NULL;
          FpPrint *probe = fp_print_new (device);
          guint idx = 0;

          lapis_fill_print (probe, self->match_gid, self->match_fid);
          fpi_device_get_identify_data (device, &prints);
          lapis_reset_session_state (self);

          if (prints && g_ptr_array_find_with_equal_func (prints, probe,
                                                          (GEqualFunc) fp_print_equal, &idx))
            fpi_device_identify_report (device, g_ptr_array_index (prints, idx), probe, NULL);
          else
            fpi_device_identify_report (device, NULL, probe, NULL);

          fpi_device_identify_complete (device, NULL);
        }
      else if (exit_code == 10 || self->got_no_match)
        {
          lapis_reset_session_state (self);
          fpi_device_identify_report (device, NULL, NULL, NULL);
          fpi_device_identify_complete (device, NULL);
        }
      else if (exit_code == 6)
        {
          lapis_reset_session_state (self);
          fpi_device_identify_report (device, NULL, NULL,
                                      fpi_device_retry_new (FP_DEVICE_RETRY_GENERAL));
          fpi_device_identify_complete (device, NULL);
        }
      else
        {
          lapis_reset_session_state (self);
          fpi_device_identify_complete (device,
                                        fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                                  "Goodix TEE verify failed (exit=%d)",
                                                                  exit_code));
        }
      break;

    case FPI_DEVICE_ACTION_LIST:
      if (is_cancelled)
        {
          lapis_reset_session_state (self);
          fpi_device_list_complete (device, NULL, cancel_err);
        }
      else if (exit_code == 0 && self->list_prints)
        {
          g_autoptr(GPtrArray) res = g_steal_pointer (&self->list_prints);
          lapis_reset_session_state (self);
          fpi_device_list_complete (device, g_steal_pointer (&res), NULL);
        }
      else
        {
          lapis_reset_session_state (self);
          fpi_device_list_complete (device, NULL,
                                    fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                              "Goodix TEE enumerate failed (exit=%d)",
                                                              exit_code));
        }
      break;

    case FPI_DEVICE_ACTION_DELETE:
      lapis_reset_session_state (self);
      if (is_cancelled)
        fpi_device_delete_complete (device, cancel_err);
      else if (exit_code == 0)
        fpi_device_delete_complete (device, NULL);
      else
        fpi_device_delete_complete (device,
                                    fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                              "Goodix TEE delete failed (exit=%d)",
                                                              exit_code));
      break;

    case FPI_DEVICE_ACTION_CLEAR_STORAGE:
      lapis_reset_session_state (self);
      if (is_cancelled)
        fpi_device_clear_storage_complete (device, cancel_err);
      else if (exit_code == 0)
        fpi_device_clear_storage_complete (device, NULL);
      else
        fpi_device_clear_storage_complete (device,
                                           fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                                     "Goodix TEE clear storage failed (exit=%d)",
                                                                     exit_code));
      break;

    case FPI_DEVICE_ACTION_NONE:
    case FPI_DEVICE_ACTION_PROBE:
    case FPI_DEVICE_ACTION_OPEN:
    case FPI_DEVICE_ACTION_CLOSE:
    case FPI_DEVICE_ACTION_VERIFY:
    case FPI_DEVICE_ACTION_CAPTURE:
    default:
      g_clear_error (&cancel_err);
      lapis_reset_session_state (self);
      break;
    }
}

static void
on_proc_wait_done (GObject *source, GAsyncResult *result, gpointer user_data)
{
  g_autoptr(FpiDeviceLapis) self = FPI_DEVICE_LAPIS (user_data);
  GSubprocess *proc = G_SUBPROCESS (source);
  GError *error = NULL;
  gint exit_code = -1;

  if (g_subprocess_wait_finish (proc, result, &error))
    {
      if (g_subprocess_get_if_exited (proc))
        exit_code = g_subprocess_get_exit_status (proc);
      else if (g_subprocess_get_if_signaled (proc))
        exit_code = 128 + g_subprocess_get_term_sig (proc);
    }

  lapis_finish_action (self, exit_code, error);
}

static void
on_stdout_line (GObject *source, GAsyncResult *result, gpointer user_data)
{
  g_autoptr(FpiDeviceLapis) self = FPI_DEVICE_LAPIS (user_data);
  GDataInputStream *stream = G_DATA_INPUT_STREAM (source);
  g_autoptr(GError) error = NULL;
  gsize len = 0;
  g_autofree gchar *line = g_data_input_stream_read_line_finish (stream, result, &len, &error);

  if (line != NULL)
    {
      lapis_handle_line (self, line);
      g_data_input_stream_read_line_async (stream, G_PRIORITY_DEFAULT, NULL,
                                           on_stdout_line, g_object_ref (self));
      return;
    }

  if (self->proc)
    g_subprocess_wait_async (self->proc, NULL, on_proc_wait_done, g_object_ref (self));
}

static gboolean
lapis_spawn_helper (FpiDeviceLapis *self, const gchar * const *argv, GError **error)
{
  GInputStream *raw_out;

  self->proc = g_subprocess_newv (argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE, error);
  if (!self->proc)
    return FALSE;

  raw_out = g_subprocess_get_stdout_pipe (self->proc);
  self->stdout_stream = g_data_input_stream_new (raw_out);
  g_data_input_stream_read_line_async (self->stdout_stream, G_PRIORITY_DEFAULT, NULL,
                                       on_stdout_line, g_object_ref (self));
  return TRUE;
}

static void
lapis_enroll (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);
  g_autofree gchar *helper = lapis_helper_path ("lapis-fp-enroll");
  const gchar *argv[] = { helper, NULL };
  GError *error = NULL;

  lapis_reset_session_state (self);
  if (!lapis_spawn_helper (self, argv, &error))
    fpi_device_enroll_complete (device, NULL, error);
}

static void
lapis_identify (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);
  g_autofree gchar *helper = lapis_helper_path ("lapis-fp-verify");
  const gchar *argv[] = { helper, NULL };
  GError *error = NULL;

  lapis_reset_session_state (self);
  if (!lapis_spawn_helper (self, argv, &error))
    fpi_device_identify_complete (device, error);
}

static void
lapis_list (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);
  g_autofree gchar *helper = lapis_helper_path ("lapis-fp-list");
  const gchar *argv[] = { helper, NULL };
  GError *error = NULL;

  lapis_reset_session_state (self);
  self->list_prints = g_ptr_array_new_with_free_func (g_object_unref);
  if (!lapis_spawn_helper (self, argv, &error))
    {
      lapis_reset_session_state (self);
      fpi_device_list_complete (device, NULL, error);
    }
}

static void
lapis_delete (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);
  FpPrint *print = NULL;
  guint32 gid = 0, fid = 0;
  g_autofree gchar *helper = NULL;
  g_autofree gchar *gid_str = NULL;
  g_autofree gchar *fid_str = NULL;
  GError *error = NULL;

  fpi_device_get_delete_data (device, &print);
  if (!lapis_extract_print (print, &gid, &fid))
    {
      fpi_device_delete_complete (device,
                                  fpi_device_error_new (FP_DEVICE_ERROR_DATA_INVALID));
      return;
    }

  helper = lapis_helper_path ("lapis-fp-delete");
  gid_str = g_strdup_printf ("%u", gid);
  fid_str = g_strdup_printf ("%u", fid);
  const gchar *argv[] = { helper, gid_str, fid_str, NULL };

  lapis_reset_session_state (self);
  if (!lapis_spawn_helper (self, argv, &error))
    fpi_device_delete_complete (device, error);
}

static guint32
lapis_configured_gid (void)
{
  const gchar *env = g_getenv ("LAPIS_GID");
  guint64 val;
  gchar *end = NULL;

  if (!env || !*env)
    return LAPIS_DEFAULT_GID;
  errno = 0;
  val = g_ascii_strtoull (env, &end, 10);
  if (errno || !end || *end != '\0' || val > G_MAXUINT32)
    return LAPIS_DEFAULT_GID;
  return (guint32) val;
}

static void
lapis_clear_storage (FpDevice *device)
{
  FpiDeviceLapis *self = FPI_DEVICE_LAPIS (device);
  g_autofree gchar *helper = lapis_helper_path ("lapis-fp-delete");
  g_autofree gchar *gid_str = g_strdup_printf ("%u", lapis_configured_gid ());
  const gchar *argv[] = { helper, gid_str, "0", NULL };
  GError *error = NULL;

  lapis_reset_session_state (self);
  if (!lapis_spawn_helper (self, argv, &error))
    fpi_device_clear_storage_complete (device, error);
}

static void
fpi_device_lapis_init (FpiDeviceLapis *self)
{
}

static void
fpi_device_lapis_class_init (FpiDeviceLapisClass *klass)
{
  FpDeviceClass *d = FP_DEVICE_CLASS (klass);

  d->id = "lapis";
  d->full_name = "Lenovo TB520FU Goodix (TEE)";
  d->type = FP_DEVICE_TYPE_UDEV;
  d->id_table = ids;
  d->scan_type = FP_SCAN_TYPE_PRESS;
  d->nr_enroll_stages = LAPIS_NR_ENROLL_STAGES;
  d->temp_hot_seconds = -1;

  d->open = lapis_open;
  d->close = lapis_close;
  d->enroll = lapis_enroll;
  d->identify = lapis_identify;
  d->list = lapis_list;
  d->delete = lapis_delete;
  d->clear_storage = lapis_clear_storage;
  d->cancel = lapis_cancel;

  fpi_device_class_auto_initialize_features (d);
  d->features |= FP_DEVICE_FEATURE_DUPLICATES_CHECK;
}
