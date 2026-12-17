#include "sdk_symbol.hpp"
#include <modrelay/native.h>
#include <modrelay/text.h>
#include <atomic>

namespace {
using modrelay::switch_native::sdk_symbol;
struct KeyboardConfig {
    alignas(8) unsigned char data[0x3c0]{};
};

struct KeyboardArguments {
    KeyboardConfig config{};
    int32_t initialTextOffset{}, initialTextLength{};
    unsigned char dictionary[0x108]{};
    void* workBuffer{};
    size_t workSize{};
    void* textCheckBuffer{};
    size_t textCheckSize{};
};
static_assert(offsetof(KeyboardArguments, workBuffer) == 0x4d0);
static_assert(sizeof(KeyboardArguments) == 0x4f0);

struct KeyboardString {
    char16_t* text;
    size_t size;
};

struct KeyboardApi {
    using Caption = void (*)(KeyboardConfig*, const char16_t*);
    size_t (*workSize)(bool) = sdk_symbol<decltype(workSize)>("_ZN2nn5swkbd25GetRequiredWorkBufferSizeEb");
    size_t (*stringSize)() = sdk_symbol<decltype(stringSize)>("_ZN2nn5swkbd27GetRequiredStringBufferSizeEv");
    void (*preset)(KeyboardConfig*, int) = sdk_symbol<decltype(preset)>("_ZN2nn5swkbd10MakePresetEPNS0_14KeyboardConfigENS0_6PresetE");
    Caption header = sdk_symbol<Caption>("_ZN2nn5swkbd13SetHeaderTextEPNS0_14KeyboardConfigEPKDs");
    Caption subText = sdk_symbol<Caption>("_ZN2nn5swkbd10SetSubTextEPNS0_14KeyboardConfigEPKDs");
    void (*initial)(KeyboardArguments*, const char16_t*) = sdk_symbol<decltype(initial)>("_ZN2nn5swkbd14SetInitialTextEPNS0_15ShowKeyboardArgEPKDs");
    uint32_t (*show)(KeyboardString*, const KeyboardArguments&) = sdk_symbol<decltype(show)>("_ZN2nn5swkbd12ShowKeyboardEPNS0_6StringERKNS0_15ShowKeyboardArgE");

    bool available() const { return workSize && stringSize && preset && header && subText && initial && show; }
};

alignas(0x1000) unsigned char workBuffer[0x1000];
alignas(0x1000) char16_t textBuffer[0x800];
std::atomic<uint32_t> keyboardError{};
}

extern "C" uint32_t mr_switch_keyboard_error(void) {
    return keyboardError.load(std::memory_order_relaxed);
}

extern "C" mr_transfer_status mr_switch_text_keyboard(const mr_text_prompt* prompt, char* out,
                                                      unsigned capacity) {
    if (!prompt || !out || !capacity || !prompt->max_length || prompt->max_length > MR_TEXT_PROMPT_MAX)
        return MR_TRANSFER_INVALID_ARGUMENT;
    out[0] = 0;
    keyboardError.store(0x20000000, std::memory_order_relaxed);
    const KeyboardApi api;
    if (!api.available()) {
        keyboardError.store(0x2000f201, std::memory_order_relaxed);
        return MR_TRANSFER_UNAVAILABLE;
    }
    const size_t workSize = api.workSize(false);
    const size_t stringSize = api.stringSize();
    if (workSize != sizeof(workBuffer) || !stringSize ||
        stringSize > sizeof(textBuffer) || stringSize % sizeof(char16_t)) {
        keyboardError.store(0x30000001, std::memory_order_relaxed);
        return MR_TRANSFER_UNAVAILABLE;
    }

    // Headers hold 64 characters; the help line and the text more.
    char16_t header[65], help[129], initial[MR_TEXT_PROMPT_MAX + 1];
    const auto convert = [](const char* text, char16_t* units, unsigned size) {
        mr_utf8_to_utf16(text, reinterpret_cast<uint16_t*>(units), size);
    };
    convert(prompt->title, header, sizeof(header) / sizeof(*header));
    convert(prompt->subtitle, help, sizeof(help) / sizeof(*help));
    convert(prompt->initial, initial, prompt->max_length + 1);
    for (;;) {
        std::memset(workBuffer, 0, sizeof(workBuffer));
        std::memset(textBuffer, 0, sizeof(textBuffer));
        KeyboardArguments args{};
        args.workBuffer = workBuffer;
        args.workSize = workSize;
        api.preset(&args.config, 0);
        const uint32_t maxLength = prompt->max_length;
        constexpr uint32_t oneLine = 1;
        std::memcpy(args.config.data + 0x3ac, &maxLength, sizeof(maxLength));
        std::memcpy(args.config.data + 0x3b0, &oneLine, sizeof(oneLine));
        api.header(&args.config, header);
        if (help[0]) api.subText(&args.config, help);
        api.initial(&args, initial);
        KeyboardString output{textBuffer, stringSize};
        keyboardError.store(0xa0000000, std::memory_order_relaxed);
        const uint32_t rc = api.show(&output, args) & 0x3fffff;
        if (rc) {
            const bool cancelled = rc == 0x29f;
            keyboardError.store(cancelled ? 0 : 0xa0000000 | rc, std::memory_order_relaxed);
            return cancelled ? MR_TRANSFER_CANCELLED : MR_TRANSFER_UNAVAILABLE;
        }

        unsigned length = 0;
        while (length < prompt->max_length && length < stringSize / sizeof(char16_t) && textBuffer[length])
            ++length;
        const auto* units = reinterpret_cast<const uint16_t*>(textBuffer);
        if (!textBuffer[length] && mr_utf16_to_utf8(units, length, out, capacity) &&
            (!prompt->accept || prompt->accept(prompt->context, out))) {
            keyboardError.store(0, std::memory_order_relaxed);
            return MR_TRANSFER_OK;
        }
        out[0] = 0;
        // Show the refused text again, under the retry header.
        std::memcpy(initial, textBuffer, length * sizeof(char16_t));
        initial[length] = 0;
        if (prompt->retry_title) convert(prompt->retry_title, header, sizeof(header) / sizeof(*header));
    }
}
