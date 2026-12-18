// Compile against the patched PipeWire source tree with tests/pulse-card.sh.
#include <assert.h>
#include <spa/pod/builder.h>
#include "manager.c"

int main(void)
{
	struct pw_properties *props = pw_properties_new(PW_KEY_MEDIA_CLASS, "Audio/Device",
			PW_KEY_DEVICE_API, "alsa", NULL);
	struct pw_device_info info = { .props = &props->dict };
	struct pw_manager_object o = { .type = PW_TYPE_INTERFACE_Device,
		.props = props, .info = &info };
	struct pw_manager_param profile = { .id = SPA_PARAM_Profile };
	struct pw_manager_param entry = { .id = SPA_PARAM_EnumProfile };
	uint8_t buf[1024];
	struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));

	spa_list_init(&o.param_list);
	assert(!card_ready(&o));
	entry.param = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamProfile,
			entry.id, SPA_PARAM_PROFILE_index, SPA_POD_Int(3),
			SPA_PARAM_PROFILE_name, SPA_POD_String("HiFi"));
	spa_list_append(&o.param_list, &entry.link);
	assert(!card_ready(&o));
	profile.param = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamProfile,
			profile.id, SPA_PARAM_PROFILE_index, SPA_POD_Int(2));
	spa_list_append(&o.param_list, &profile.link);
	assert(!card_ready(&o));
	profile.param = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamProfile,
			profile.id, SPA_PARAM_PROFILE_index, SPA_POD_Int(3));
	assert(card_ready(&o));
	spa_list_remove(&entry.link);
	assert(!card_ready(&o));
	pw_properties_free(props);
	return 0;
}
