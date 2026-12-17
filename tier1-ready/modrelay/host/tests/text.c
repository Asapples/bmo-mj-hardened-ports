#include <modrelay/text.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

static unsigned length16(const uint16_t* text) {
    unsigned length = 0;
    while (text[length]) ++length;
    return length;
}

int main(void) {
    uint16_t units[32];
    char bytes[32];

    // ASCII, accents, a character outside the BMP: there and back.
    const char* samples[] = {"192.168.1.10:8000", "Cl\xc3\xa9 \xe2\x82\xac", "\xf0\x9f\x8e\xae!"};
    for (unsigned i = 0; i < 3; ++i) {
        mr_utf8_to_utf16(samples[i], units, 32);
        CHECK(mr_utf16_to_utf8(units, length16(units), bytes, sizeof(bytes)));
        CHECK(!strcmp(bytes, samples[i]));
    }
    mr_utf8_to_utf16("\xf0\x9f\x8e\xae", units, 16);
    CHECK(units[0] == 0xd83c && units[1] == 0xdfae && !units[2]);

    // Malformed UTF-8 becomes '?'; a null text is empty.
    mr_utf8_to_utf16("a\xff" "b\xc3", units, 16);
    CHECK(units[0] == 'a' && units[1] == '?' && units[2] == 'b' && units[3] == '?' && !units[4]);
    mr_utf8_to_utf16("\xc0\xaf\xed\xa0\x80", units, 16);  // overlong '/', encoded surrogate
    for (unsigned i = 0; units[i]; ++i) CHECK(units[i] == '?');
    mr_utf8_to_utf16(NULL, units, 16);
    CHECK(!units[0]);

    // The output always ends, and a surrogate pair is never cut in two.
    mr_utf8_to_utf16("abcdef", units, 4);
    CHECK(units[0] == 'a' && units[2] == 'c' && !units[3]);
    mr_utf8_to_utf16("ab\xf0\x9f\x8e\xae", units, 4);
    CHECK(units[1] == 'b' && !units[2]);

    // Refused UTF-16: lone surrogates, an embedded terminator, no room.
    const uint16_t lone_high[] = {'a', 0xd800, 'b'}, lone_low[] = {0xdc00}, cut[] = {'a', 0xd800};
    const uint16_t inner_zero[] = {'a', 0, 'b'}, euro[] = {0x20ac, 0x20ac};
    CHECK(!mr_utf16_to_utf8(lone_high, 3, bytes, sizeof(bytes)) && !bytes[0]);
    CHECK(!mr_utf16_to_utf8(lone_low, 1, bytes, sizeof(bytes)));
    CHECK(!mr_utf16_to_utf8(cut, 2, bytes, sizeof(bytes)));
    CHECK(!mr_utf16_to_utf8(inner_zero, 3, bytes, sizeof(bytes)));
    CHECK(!mr_utf16_to_utf8(euro, 2, bytes, 6) && !bytes[0]);   // needs 7 bytes
    CHECK(mr_utf16_to_utf8(euro, 2, bytes, 7) && strlen(bytes) == 6);
    CHECK(!mr_utf16_to_utf8(euro, 0, bytes, 0));
    CHECK(mr_utf16_to_utf8(euro, 0, bytes, 1) && !bytes[0]);

    puts("TEXT_OK");
    return 0;
}
