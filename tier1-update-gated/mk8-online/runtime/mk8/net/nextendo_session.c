// Only the refresh token can be shared with another game started by this launcher.
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "net/secure_store.h"
#ifdef _WIN32
#include <windows.h>
#include <wincred.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#endif

static pthread_mutex_t session_lock = PTHREAD_MUTEX_INITIALIZER;
static char refresh[600], username[64], backend[16] = "ours";

#if defined(_WIN32) || defined(__linux__)
static const char *credential_target(void) {
    static const char prefix[]="MK8-online/Nextendo/v1/";
    const char *target=getenv("MK8_NEXTENDO_CREDENTIAL");
    if (!target || strncmp(target,prefix,sizeof prefix-1) || getenv("RECOMP_NEXTENDO_API")) return NULL;
    const char *hash=target+sizeof prefix-1;
    return strlen(hash)==64 && strspn(hash,"0123456789abcdef")==64 ? target : NULL;
}
#endif

#ifdef _WIN32
static void restore_refresh(const char *target) {
    PCREDENTIALA credential=NULL;
    if (!target || !CredReadA(target,CRED_TYPE_GENERIC,0,&credential)) return;
    DWORD size=credential->CredentialBlobSize;
    BYTE *blob=credential->CredentialBlob;
    if (size && size<sizeof refresh && blob && !memchr(blob,0,size) &&
        !memchr(blob,'\r',size) && !memchr(blob,'\n',size)) {
        memcpy(refresh,blob,size);
        refresh[size]=0;
    }
    if (blob) SecureZeroMemory(blob,size);
    CredFree(credential);
}

static bool save_refresh(const char *target) {
    if (!target) return true;
    if (!refresh[0])
        return CredDeleteA(target,CRED_TYPE_GENERIC,0) || GetLastError()==ERROR_NOT_FOUND;
    CREDENTIALA credential={0};
    credential.Type=CRED_TYPE_GENERIC;
    credential.TargetName=(LPSTR)target;
    credential.CredentialBlob=(BYTE *)refresh;
    credential.CredentialBlobSize=(DWORD)strlen(refresh);
    credential.Persist=CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteA(&credential,0)!=0;
}
#elif defined(__linux__)
bool mk8_keyring_restore(const char *profile,char *out,size_t cap);
bool mk8_keyring_save(const char *profile,const char *token);

bool mk8_nextendo_forget_saved(void) {
    return mk8_keyring_save(credential_target(),"");
}
#endif

// Share the current grant with the launcher and keep rotations in the user's vault.
static bool launcher_refresh(bool write_value) {
#ifdef _WIN32
    const char *name = getenv("MK8_NEXTENDO_SESSION");
    if (!name || strncmp(name, "Local\\MK8-Nextendo-", sizeof("Local\\MK8-Nextendo-")-1)) return true;
    HANDLE handle = OpenFileMappingA(FILE_MAP_WRITE, FALSE, name);
    char *shared = handle ? MapViewOfFile(handle, FILE_MAP_WRITE, 0, 0, sizeof refresh) : NULL;
    // A detached game still owns the data lock. A launcher-only helper whose launcher exited does not.
    const char *target = shared || getenv("LARECOMP_GAME_LIB") ? credential_target() : NULL;
    bool saved=true;
    if (write_value) saved=save_refresh(target);
    else if (shared && shared[0] && memchr(shared,0,sizeof refresh)) memcpy(refresh,shared,sizeof refresh);
    else restore_refresh(target);
    if (shared) {
        memcpy(shared, refresh, sizeof refresh);
        UnmapViewOfFile(shared);
    }
    if (handle) CloseHandle(handle);
    return saved;
#elif defined(__linux__)
    const char *path = getenv("MK8_NEXTENDO_SESSION");
    if (!path || strncmp(path, "/proc/", 6)) return true;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    const char *target = fd >= 0 || getenv("LARECOMP_GAME_LIB") ? credential_target() : NULL;
    bool ok=true;
    if (write_value) ok=!target || mk8_keyring_save(target,refresh);
    else {
        char shared[sizeof refresh];
        if (fd >= 0 && pread(fd,shared,sizeof shared,0)==sizeof shared && shared[0] && memchr(shared,0,sizeof shared))
            memcpy(refresh,shared,sizeof refresh);
        else if (!mk8_keyring_restore(target,refresh,sizeof refresh)) {
            if (fd >= 0) close(fd);
            return true;
        }
    }
    if (fd >= 0) {
        const ssize_t written=pwrite(fd,refresh,sizeof refresh,0);
        (void)written;
        close(fd);
    }
    return ok;
#else
    (void)write_value;
    return true;
#endif
}

bool mk8_nextendo_enabled(void) {
    const char *value = getenv("MK8_NEXTENDO_TEST");
    return value && !strcmp(value, "1");
}

static char *entry(const char *key, size_t *cap) {
    if (!strcmp(key, "refresh_token")) { *cap = sizeof refresh; return refresh; }
    if (!strcmp(key, "username")) { *cap = sizeof username; return username; }
    return NULL;
}

bool secure_get(const char *key, char *out, size_t cap) {
    pthread_mutex_lock(&session_lock);
    size_t size;
    char *value = entry(key, &size);
    if (value == refresh) launcher_refresh(false);
    bool ok = value && value[0] && strlen(value) < cap;
    if (cap) out[0] = 0;
    if (ok) strcpy(out, value);
    pthread_mutex_unlock(&session_lock);
    return ok;
}

bool secure_set(const char *key, const char *value) {
    pthread_mutex_lock(&session_lock);
    size_t size;
    char *dest = entry(key, &size);
    bool ok = dest && strlen(value) < size && !strpbrk(value, "\r\n");
    if (ok) { memset(dest, 0, size); strcpy(dest, value); }
    if (ok && dest == refresh) ok=launcher_refresh(true);
    pthread_mutex_unlock(&session_lock);
    return ok;
}

void secure_del(const char *key) {
    pthread_mutex_lock(&session_lock);
    size_t size;
    char *dest = entry(key, &size);
    if (dest) { volatile char *p = dest; while (size--) *p++ = 0; }
    if (dest == refresh) launcher_refresh(true);
    pthread_mutex_unlock(&session_lock);
}

bool game_net_config(const char *key, char *out, size_t cap) {
    pthread_mutex_lock(&session_lock);
    bool ok = !strcmp(key, "backend") && strlen(backend) < cap;
    if (ok) strcpy(out, backend);
    pthread_mutex_unlock(&session_lock);
    return ok;
}

void game_net_config_set(const char *key, const char *value) {
    if (strcmp(key, "backend") || (strcmp(value, "ours") && strcmp(value, "nextendo"))) return;
    if (!strcmp(value, "nextendo") && !mk8_nextendo_enabled()) return;
    pthread_mutex_lock(&session_lock);
    strcpy(backend, value);
    pthread_mutex_unlock(&session_lock);
}
