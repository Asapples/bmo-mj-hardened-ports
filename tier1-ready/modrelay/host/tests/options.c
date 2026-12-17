/* options.h: the game's Hub's changes, taken with the Hub DLL's requests. */
#include <modrelay/language.h>
#include <modrelay/options.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

static mr_config_bus bus;

/* A request as the Hub DLL writes it. */
static void request(mr_config_slot* slot, mr_config_value value) {
    mr_config_command* command = (mr_config_command*)((uintptr_t)slot + slot->command_delta);
    const uint32_t sequence = mr_config_load(&command->sequence) | 1u;
    mr_config_store(&command->sequence, sequence);
    command->value = value;
    mr_config_store(&command->sequence, sequence + 1);
}

int main(void) {
    mr_config_init(&bus, "options-test");
    mr_config_slot* flag = mr_config_define(&bus, "flag", MR_CONFIG_BOOL, mr_config_bool(false));
    mr_config_slot* number = mr_config_define(&bus, "number", MR_CONFIG_INT, mr_config_int(0));
    mr_config_slot* language = mr_language_define(&bus, MR_LANGUAGE_FRENCH);
    mr_config_slot* slots[40];
    for (unsigned i = 0; i < 40; ++i) {
        char key[16];
        snprintf(key, sizeof key, "slot.%u", i);
        slots[i] = mr_config_define(&bus, key, MR_CONFIG_INT, mr_config_int(0));
    }
    mr_config_seal(&bus);
    mr_config_value value;

    /* Nothing waits; a value the setting refuses is not kept. */
    CHECK(!mr_option_take(flag, &value));
    mr_config_value bad = mr_config_int(2);
    CHECK(!mr_option_set(flag, bad) && !mr_option_take(flag, &value));
    CHECK(!mr_option_set(NULL, mr_config_bool(true)));

    /* A change is taken once; a newer change of the same setting replaces it. */
    CHECK(mr_option_set(number, mr_config_int(5)) && mr_option_set(number, mr_config_int(7)));
    CHECK(mr_option_take(number, &value) && value.integer == 7);
    CHECK(!mr_option_take(number, &value));

    /* The game's change first, then the Hub's request on the next take. */
    request(flag, mr_config_bool(false));
    CHECK(mr_option_set(flag, mr_config_bool(true)));
    CHECK(mr_option_take(flag, &value) && value.boolean == 1);
    CHECK(mr_option_take(flag, &value) && value.boolean == 0);
    CHECK(!mr_option_take(flag, &value));

    /* Each setting's change waits apart, up to MR_OPTION_PENDING. */
    for (unsigned i = 0; i < MR_OPTION_PENDING; ++i) CHECK(mr_option_set(slots[i], mr_config_int((int32_t)i + 1)));
    CHECK(!mr_option_set(slots[MR_OPTION_PENDING], mr_config_int(1)));
    CHECK(mr_option_set(slots[3], mr_config_int(99)));
    for (unsigned i = MR_OPTION_PENDING; i-- > 0;)
        CHECK(mr_option_take(slots[i], &value) && value.integer == (i == 3 ? 99 : (int32_t)i + 1));
    CHECK(mr_option_set(slots[MR_OPTION_PENDING], mr_config_int(1)) && mr_option_take(slots[MR_OPTION_PENDING], &value));

    /* The Hub's language: the mod's default, then the player's choice; another number is refused. */
    CHECK(language && language->type == MR_CONFIG_ENUM && language->applied.integer == MR_LANGUAGE_FRENCH);
    mr_language_update(language);
    CHECK(language->applied.integer == MR_LANGUAGE_FRENCH);
    CHECK(mr_option_set(language, mr_config_int(MR_LANGUAGE_ENGLISH)));
    mr_language_update(language);
    CHECK(language->applied.integer == MR_LANGUAGE_ENGLISH);
    CHECK(mr_option_set(language, mr_config_int(MR_LANGUAGE_COUNT)));
    mr_language_update(language);
    CHECK(language->applied.integer == MR_LANGUAGE_ENGLISH);
    request(language, mr_config_int(MR_LANGUAGE_FRENCH));
    mr_language_update(language);
    CHECK(language->applied.integer == MR_LANGUAGE_FRENCH);
    mr_language_update(NULL);
    puts("OPTIONS_OK");
    return 0;
}
