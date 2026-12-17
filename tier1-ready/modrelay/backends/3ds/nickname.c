#include <modrelay/nickname.h>
#include <modrelay/options.h>

void mr_3ds_publish_nickname(mr_config_slot* name, mr_config_slot* custom) {
    mr_config_value value;
    if (!name || !custom || !mr_option_take(custom, &value)) return;
    // Blank brings the system's name back.
    mr_config_publish(custom, mr_profile_choice(value));
    mr_config_publish(name, custom->applied.text[0] ? custom->applied : mr_3ds_system_nickname());
}
