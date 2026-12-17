#include "sdk_symbol.hpp"
#include <modrelay/native.h>

// nn::fs on the save data the game mounted, so the files land with its saves
// on the console, in an emulator and in a recompilation.
namespace {
using modrelay::switch_native::sdk_symbol;

struct FileHandle { void* handle; };
struct WriteOption { int flags; };
constexpr int openRead = 1, openWrite = 2, openAppend = 4, writeFlush = 1;

struct FileApi {
    uint32_t (*entryType)(int*, const char*) =
        sdk_symbol<decltype(entryType)>("_ZN2nn2fs12GetEntryTypeEPNS0_18DirectoryEntryTypeEPKc");
    uint32_t (*create)(const char*, int64_t) = sdk_symbol<decltype(create)>("_ZN2nn2fs10CreateFileEPKcl");
    uint32_t (*open)(FileHandle*, const char*, int) =
        sdk_symbol<decltype(open)>("_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci");
    uint32_t (*size)(int64_t*, FileHandle) = sdk_symbol<decltype(size)>("_ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE");
    uint32_t (*resize)(FileHandle, int64_t) = sdk_symbol<decltype(resize)>("_ZN2nn2fs11SetFileSizeENS0_10FileHandleEl");
    uint32_t (*read)(uint64_t*, FileHandle, int64_t, void*, uint64_t) =
        sdk_symbol<decltype(read)>("_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm");
    uint32_t (*write)(FileHandle, int64_t, const void*, uint64_t, const WriteOption&) =
        sdk_symbol<decltype(write)>("_ZN2nn2fs9WriteFileENS0_10FileHandleElPKvmRKNS0_11WriteOptionE");
    void (*close)(FileHandle) = sdk_symbol<decltype(close)>("_ZN2nn2fs9CloseFileENS0_10FileHandleE");
    uint32_t (*commit)(const char*) = sdk_symbol<decltype(commit)>("_ZN2nn2fs6CommitEPKc");
    const void* (*context)() = sdk_symbol<decltype(context)>("_ZN2nn2fs25GetCurrentThreadFsContextEv");
    void (*setContext)(const void*) =
        sdk_symbol<decltype(setContext)>("_ZN2nn2fs25SetCurrentThreadFsContextEPKNS0_9FsContextE");
    void (*disableAbort)(void*) = sdk_symbol<decltype(disableAbort)>("_ZN2nn2fs23ScopedAutoAbortDisablerC1Ev");

    bool available() const {
        return entryType && create && open && size && resize && read && write && close && commit &&
               context && setContext && disableAbort;
    }
};

// Lazy resolution on the game thread without a C++ local-static guard.
constinit FileApi files{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                        nullptr, nullptr, nullptr};

// By default nn::fs ends the game on most failures, an unmounted save data
// included. Within this scope, failures return to the caller on this thread;
// the destructor gives the thread its previous context back, as the SDK's
// ScopedAutoAbortDisabler destructor does.
struct ReturnFailures {
    const void* previous = files.context();
    alignas(8) unsigned char disabler[16];
    ReturnFailures() { files.disableAbort(disabler); }
    ~ReturnFailures() { files.setContext(previous); }
};
constexpr unsigned pathSize = 96;

// "mount:/name" in out, once the game has mounted its save data.
bool path(const char* mount, const char* name, char (&out)[pathSize]) {
    unsigned length = 0;
    for (const char* part : {mount, ":/"})
        for (; *part; ++part) {
            if (length + 1 >= pathSize) return false;
            out[length++] = *part;
        }
    out[length] = 0;
    int type = 0;
    // Callers hold a ReturnFailures scope.
    if (files.entryType(&type, out) != 0) return false;
    for (; *name; ++name) {
        if (length + 1 >= pathSize) return false;
        out[length++] = *name;
    }
    out[length] = 0;
    return true;
}

int read_file(void* context, const char* name, void* data, unsigned capacity) {
    const auto* mount = static_cast<const char*>(context);
    char file[pathSize];
    if (!files.available()) files = FileApi{};
    if (!files.available()) return MR_STORAGE_UNAVAILABLE;
    const ReturnFailures scope;
    if (!path(mount, name, file)) return MR_STORAGE_UNAVAILABLE;
    int type = 0;
    if (files.entryType(&type, file) != 0) return MR_STORAGE_MISSING;
    FileHandle handle{};
    if (files.open(&handle, file, openRead) != 0) return MR_STORAGE_UNAVAILABLE;
    int64_t size = 0;
    uint64_t read = 0;
    const bool ok = files.size(&size, handle) == 0 && size >= 0 &&
        files.read(&read, handle, 0, data, size < capacity ? uint64_t(size) : capacity) == 0;
    files.close(handle);
    return ok ? int(read) : MR_STORAGE_UNAVAILABLE;
}

bool write_file(void* context, const char* name, const void* data, unsigned size) {
    const auto* mount = static_cast<const char*>(context);
    char file[pathSize];
    if (!files.available()) files = FileApi{};
    if (!files.available()) return false;
    const ReturnFailures scope;
    if (!path(mount, name, file)) return false;
    int type = 0;
    if (files.entryType(&type, file) != 0 && files.create(file, size) != 0) return false;
    FileHandle handle{};
    if (files.open(&handle, file, openWrite | openAppend) != 0) return false;
    const WriteOption flush{writeFlush};
    const bool ok = files.resize(handle, size) == 0 && files.write(handle, 0, data, size, flush) == 0;
    files.close(handle);
    // Commit makes the save data durable, the game's pending writes included.
    return ok && files.commit(mount) == 0;
}
}

extern "C" mr_storage_driver mr_switch_storage_driver(const char* mount) {
    return {const_cast<char*>(mount), read_file, write_file};
}
