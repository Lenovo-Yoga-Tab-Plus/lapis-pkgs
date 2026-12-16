/*
 * gsd-power's ambient path anchors on the first lux sample and then swings
 * the panel for a small change in light. Drop only that call. The Settings
 * switch stays, and lapis-autobright follows it with the Android curve.
 *
 * SetAutoBrightnessTarget has no return value. Both paths answer with
 * the empty tuple a real reply would carry. Completing the async call
 * with an error makes gsd-power log every lux sample.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

typedef void (*async_ready_fn)(void *source, void *res, void *user_data);
typedef void (*proxy_call_fn)(void *proxy, const char *method, void *params,
			      int flags, int timeout, void *cancellable,
			      async_ready_fn callback, void *user_data);
typedef void *(*proxy_call_sync_fn)(void *proxy, const char *method, void *params,
				    int flags, int timeout, void *cancellable,
				    void **error);
typedef void *(*task_new_fn)(void *source, void *cancellable,
			     async_ready_fn callback, void *task_data,
			     void (*task_data_destroy)(void *));
typedef void (*task_return_pointer_fn)(void *task, void *result,
				       void (*result_destroy)(void *));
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

/* Matches gio/gdbusproxy.c ReplyData on Linux. finish() frees it. */
struct reply_data {
	void *value;
	void *fd_list;
};

static void reply_data_free(void *mem)
{
	struct reply_data *data = mem;
	static void (*variant_unref)(void *);

	if (!data)
		return;
	if (!variant_unref)
		variant_unref = dlsym(RTLD_DEFAULT, "g_variant_unref");
	if (variant_unref && data->value)
		variant_unref(data->value);
	free(data);
}

/*
 * g_dbus_proxy_call_finish() expects a ReplyData, not a bare GVariant.
 * Handing it the tuple makes it unref the tuple as a GObject and
 * segfaults gsd-power.
 */
static int complete_dropped(void *proxy, void *cancellable,
			    async_ready_fn callback, void *user_data)
{
	static task_new_fn task_new;
	static task_return_pointer_fn task_return_pointer;
	static object_unref_fn unref;
	struct reply_data *data;
	void *task;

	if (!callback)
		return 1;
	if (!task_new)
		task_new = dlsym(RTLD_DEFAULT, "g_task_new");
	if (!task_return_pointer)
		task_return_pointer = dlsym(RTLD_DEFAULT, "g_task_return_pointer");
	if (!unref)
		unref = dlsym(RTLD_DEFAULT, "g_object_unref");
	if (!task_new || !task_return_pointer || !unref)
		return 0;
	data = calloc(1, sizeof(*data));
	if (!data)
		return 0;
	data->value = empty_reply();
	if (!data->value) {
		free(data);
		return 0;
	}
	task = task_new(proxy, cancellable, callback, user_data, NULL);
	if (!task) {
		reply_data_free(data);
		return 0;
	}
	task_return_pointer(task, data, reply_data_free);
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
		return fn ? fn(proxy, method, params, flags, timeout,
			       cancellable, error) : NULL;
	}
	return fn ? fn(proxy, method, params, flags, timeout, cancellable, error)
		  : NULL;
}
