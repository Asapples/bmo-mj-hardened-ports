// Linux desktop persistence via the user's Secret Service. Headless installs can use the memory slot alone.
#ifdef __linux__
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct _SecretSchema SecretSchema;
typedef struct _GCancellable GCancellable;
typedef struct _GError GError;
typedef struct _GList GList;
enum { SCHEMA_NONE=0, ATTRIBUTE_STRING=0, SEARCH_ALL=2, SEARCH_UNLOCK=4 };

static struct {
    SecretSchema *(*secret_schema_new)(const char *,int,...);
    char *(*secret_password_lookup_sync)(const SecretSchema *,GCancellable *,GError **,...);
    int (*secret_password_store_sync)(const SecretSchema *,const char *,const char *,const char *,GCancellable *,GError **,...);
    int (*secret_password_clear_sync)(const SecretSchema *,GCancellable *,GError **,...);
    GList *(*secret_password_search_sync)(const SecretSchema *,int,GCancellable *,GError **,...);
    void (*secret_password_free)(char *);
    GCancellable *(*g_cancellable_new)(void);
    void (*g_cancellable_cancel)(GCancellable *);
    void (*g_object_unref)(void *);
    void (*g_list_free_full)(GList *,void (*)(void *));
    char *(*g_dbus_error_get_remote_error)(const GError *);
    void (*g_free)(void *);
    void (*g_error_free)(GError *);
} api;
static const SecretSchema *schema;
static pthread_once_t load_once=PTHREAD_ONCE_INIT;

static void load_keyring(void) {
    // Resolve the stable API at runtime so libsecret stays optional in the AppImage and headless builds.
    void *library=dlopen("libsecret-1.so.0",RTLD_NOW|RTLD_LOCAL);
    if (!library) return;
#define LOAD(name) do { api.name=(__typeof__(api.name))dlsym(library,#name); if (!api.name) { dlclose(library); return; } } while (0)
    LOAD(secret_schema_new);
    LOAD(secret_password_lookup_sync);
    LOAD(secret_password_store_sync);
    LOAD(secret_password_clear_sync);
    LOAD(secret_password_search_sync);
    LOAD(secret_password_free);
    LOAD(g_cancellable_new);
    LOAD(g_cancellable_cancel);
    LOAD(g_object_unref);
    LOAD(g_list_free_full);
    LOAD(g_dbus_error_get_remote_error);
    LOAD(g_free);
    LOAD(g_error_free);
#undef LOAD
    schema=api.secret_schema_new("org.mk8online.Nextendo",SCHEMA_NONE,"profile",ATTRIBUTE_STRING,(const char *)NULL);
}

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    GCancellable *cancel;
    bool done;
} KeyringDeadline;

static void *cancel_late_request(void *arg) {
    KeyringDeadline *request=arg;
    struct timespec limit;
    clock_gettime(CLOCK_REALTIME,&limit);
    limit.tv_sec+=5;
    pthread_mutex_lock(&request->lock);
    while (!request->done && !pthread_cond_timedwait(&request->wake,&request->lock,&limit)) {}
    bool elapsed=!request->done;
    pthread_mutex_unlock(&request->lock);
    if (elapsed) api.g_cancellable_cancel(request->cancel);
    return NULL;
}

enum Operation { LOOKUP, STORE, CLEAR };

static bool clear_entry(const char *profile,GCancellable *cancel,GError **error) {
    // Clearing alone skips locked items. Ask the provider to unlock matching items, then verify removal.
    GList *items=api.secret_password_search_sync(schema,SEARCH_ALL|SEARCH_UNLOCK,cancel,error,"profile",profile,(const char *)NULL);
    if (items) {
        api.g_list_free_full(items,api.g_object_unref);
        if (*error) return false;
        api.secret_password_clear_sync(schema,cancel,error,"profile",profile,(const char *)NULL);
        if (*error) return false;
        items=api.secret_password_search_sync(schema,SEARCH_ALL,cancel,error,"profile",profile,(const char *)NULL);
        if (items) { api.g_list_free_full(items,api.g_object_unref); return false; }
    }
    return !*error;
}

static bool keyring_request(enum Operation op,const char *profile,char *result,size_t cap,const char *token) {
    if (!profile || (!getenv("DBUS_SESSION_BUS_ADDRESS") && !getenv("XDG_RUNTIME_DIR"))) return op==CLEAR;
    pthread_once(&load_once,load_keyring);
    if (!schema) return op==CLEAR;
    KeyringDeadline request={.lock=PTHREAD_MUTEX_INITIALIZER,.wake=PTHREAD_COND_INITIALIZER,.cancel=api.g_cancellable_new()};
    pthread_t deadline;
    bool started=pthread_create(&deadline,NULL,cancel_late_request,&request)==0;
    bool ok=false;
    GError *error=NULL;
    if (started) {
        if (op==LOOKUP) {
            char *secret=api.secret_password_lookup_sync(schema,request.cancel,&error,"profile",profile,(const char *)NULL);
            if (secret) {
                size_t size=strnlen(secret,cap);
                ok=size && size<cap && !strpbrk(secret,"\r\n");
                if (ok) memcpy(result,secret,size+1);
                api.secret_password_free(secret);
            }
        } else if (op==STORE) {
            ok=api.secret_password_store_sync(schema,NULL,"MK8-online Nextendo",token,request.cancel,&error,
                "profile",profile,(const char *)NULL)!=0;
        } else ok=clear_entry(profile,request.cancel,&error);
        pthread_mutex_lock(&request.lock);
        request.done=true;
        pthread_cond_signal(&request.wake);
        pthread_mutex_unlock(&request.lock);
        pthread_join(deadline,NULL);
    }
    api.g_object_unref(request.cancel);
    pthread_cond_destroy(&request.wake);
    pthread_mutex_destroy(&request.lock);
    if (error) {
        char *name=api.g_dbus_error_get_remote_error(error);
        // A desktop without a Secret Service can still sign out of the memory-only session.
        ok=op==CLEAR && name && (!strcmp(name,"org.freedesktop.DBus.Error.ServiceUnknown") ||
            !strcmp(name,"org.freedesktop.DBus.Error.NameHasNoOwner"));
        api.g_free(name);
        api.g_error_free(error);
    }
    return ok;
}

bool mk8_keyring_restore(const char *profile,char *out,size_t cap) {
    return keyring_request(LOOKUP,profile,out,cap,NULL);
}

bool mk8_keyring_save(const char *profile,const char *token) {
    return keyring_request(*token ? STORE : CLEAR,profile,NULL,0,token);
}
#endif
