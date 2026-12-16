/*
 * gsd-power's ambient path anchors on the first lux sample and then swings
 * the panel for a small change in light. Drop only that call. The Settings
 * switch stays, and lapis-autobright follows it with the Android curve.
 *
 * SetAutoBrightnessTarget has no return value. The sync path answers
 * with the empty tuple a real reply would carry; the async path still
 * completes with an error (see complete_dropped), which costs one
 * journal line per call from gsd-power.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>

typedef void (*async_ready_fn)(void *source, void *res, void *user_data);
typedef void (*proxy_call_fn)(void *proxy, const char *method, void *params,
			      int flags, int timeout, void *cancellable,
			      async_ready_fn callback, void *user_data);
typedef void *(*proxy_call_sync_fn)(void *proxy, const char *method, void *params,
				    int flags, int timeout, void *cancellable,
				    void **error);
typedef unsigned (*quark_fn)(void);
typedef void *(*error_new_fn)(unsigned domain, int code, const char *message);
typedef void (*error_free_fn)(void *error);
typedef void *(*task_new_fn)(void *source, void *cancellable,
			     async_ready_fn callback, void *task_data,
			     void (*task_data_destroy)(void *));
typedef void (*task_return_error_fn)(void *task, void *error);
typedef void *(*variant_new_tuple_fn)(void *const *children, unsigned long n_children);
typedef void *(*variant_ref_sink_fn)(void *variant);
typedef void (*object_unref_fn)(void *object);

static int drop_auto_target(const char *method)
{
	return method && strcmp(method, "SetAutoBrightnessTarget") == 0;
}

static void release_params(void *params)
{
	static void *(*sink)(void *);
	static void (*unref)(void *);

	if (!params)
		return;
	if (!sink) {
		sink = dlsym(RTLD_NEXT, "g_variant_ref_sink");
		unref = dlsym(RTLD_NEXT, "g_variant_unref");
	}
	if (sink && unref)
		unref(sink(params));
}

static void *dropped_error(void)
{
	static quark_fn quark;
	static error_new_fn error_new;

	if (!quark)
		quark = dlsym(RTLD_DEFAULT, "g_io_error_quark");
	if (!error_new)
		error_new = dlsym(RTLD_DEFAULT, "g_error_new_literal");
	if (!quark || !error_new)
		return NULL;
	/* G_IO_ERROR_FAILED is 0. */
	return error_new(quark(), 0, "SetAutoBrightnessTarget dropped");
}

/* The reply a real SetAutoBrightnessTarget call produces: (). */
static void *empty_reply(void)
{
	static variant_new_tuple_fn new_tuple;
	static variant_ref_sink_fn ref_sink;
	void *variant;

	if (!new_tuple)
		new_tuple = dlsym(RTLD_DEFAULT, "g_variant_new_tuple");
	if (!ref_sink)
		ref_sink = dlsym(RTLD_DEFAULT, "g_variant_ref_sink");
	if (!new_tuple || !ref_sink)
		return NULL;
	variant = new_tuple(NULL, 0);
	if (!variant)
		return NULL;
	return ref_sink(variant);
}

static void free_error(void *error)
{
	static error_free_fn error_free;

	if (!error)
		return;
	if (!error_free)
		error_free = dlsym(RTLD_DEFAULT, "g_error_free");
	if (error_free)
		error_free(error);
}

/*
 * The async path completes with an error, as it always has. Faking a
 * successful reply here needs the exact GTask ownership GDBus expects
 * (the finish function unrefs both the task and the reply variant);
 * getting it wrong segfaults gsd-power. The error costs one journal
 * line per call. The sync path below can fake success safely because
 * it just returns the empty reply tuple directly.
 */
/* 1 when the callback was completed (or there was none). */
static int complete_dropped(void *proxy, void *cancellable,
			    async_ready_fn callback, void *user_data)
{
	static task_new_fn task_new;
	static task_return_error_fn task_return_error;
	static object_unref_fn unref;
	void *err;
	void *task;

	if (!callback)
		return 1;
	if (!task_new)
		task_new = dlsym(RTLD_DEFAULT, "g_task_new");
	if (!task_return_error)
		task_return_error = dlsym(RTLD_DEFAULT, "g_task_return_error");
	if (!unref)
		unref = dlsym(RTLD_DEFAULT, "g_object_unref");
	if (!task_new || !task_return_error || !unref)
		return 0;
	err = dropped_error();
	if (!err)
		return 0;
	task = task_new(proxy, cancellable, callback, user_data, NULL);
	if (!task) {
		free_error(err);
		return 0;
	}
	task_return_error(task, err);
	unref(task);
	return 1;
}

void g_dbus_proxy_call(void *proxy, const char *method, void *params,
		       int flags, int timeout, void *cancellable,
		       async_ready_fn callback, void *user_data)
{
	static proxy_call_fn real;
	proxy_call_fn fn = __atomic_load_n(&real, __ATOMIC_ACQUIRE);

	if (!fn) {
		fn = dlsym(RTLD_NEXT, "g_dbus_proxy_call");
		if (fn)
			__atomic_store_n(&real, fn, __ATOMIC_RELEASE);
	}
	if (drop_auto_target(method)) {
		if (!complete_dropped(proxy, cancellable, callback, user_data)) {
			if (fn)
				fn(proxy, method, params, flags, timeout,
				   cancellable, callback, user_data);
			return;
		}
		release_params(params);
		return;
	}
	if (fn)
		fn(proxy, method, params, flags, timeout, cancellable,
		   callback, user_data);
}

void *g_dbus_proxy_call_sync(void *proxy, const char *method, void *params,
			     int flags, int timeout, void *cancellable,
			     void **error)
{
	static proxy_call_sync_fn real;
	proxy_call_sync_fn fn = __atomic_load_n(&real, __ATOMIC_ACQUIRE);
	void *err;
	void *reply;

	if (!fn) {
		fn = dlsym(RTLD_NEXT, "g_dbus_proxy_call_sync");
		if (fn)
			__atomic_store_n(&real, fn, __ATOMIC_RELEASE);
	}
	if (drop_auto_target(method)) {
		reply = empty_reply();
		if (reply) {
			release_params(params);
			return reply;
		}
		err = dropped_error();
		if (!err)
			return fn ? fn(proxy, method, params, flags, timeout,
				       cancellable, error) : NULL;
		release_params(params);
		if (error)
			*error = err;
		else
			free_error(err);
		return NULL;
	}
	return fn ? fn(proxy, method, params, flags, timeout, cancellable, error)
		  : NULL;
}
