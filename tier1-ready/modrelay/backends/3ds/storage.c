#include "service.h"
#include <modrelay/native.h>
#include <3ds/ipc.h>
#include <3ds/result.h>
#include <3ds/svc.h>

/* fs:USER on the title's save data archive, so the files land with its saves
 * on the console, in an emulator and in a recompilation. Each call opens and
 * closes its own sessions: files change rarely. */
enum { SaveDataArchive = 4, PathEmpty = 1, PathAscii = 3, PathSize = 64 };
enum { OpenRead = 1, OpenWrite = 2, OpenCreate = 4, WriteFlush = 1, CommitSaveData = 0 };

typedef struct {
    Handle fs, file;
    u64 archive;
    bool archived;
} Session;

static Result open_session(Session *session) {
    Handle srv = 0;
    Result rc = mr_3ds_open_srv(&srv);
    if (R_FAILED(rc)) return rc;
    rc = mr_3ds_get_service(srv, &session->fs, "fs:USER");
    svcCloseHandle(srv);
    if (R_FAILED(rc)) return rc;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0x801, 0, 2);
    cmd[1] = IPC_Desc_CurProcessId();
    cmd[2] = 0;
    rc = mr_3ds_call_service(session->fs);
    if (R_FAILED(rc)) return rc;

    static const char empty[1] = "";
    cmd[0] = IPC_MakeHeader(0x80c, 3, 2);
    cmd[1] = SaveDataArchive;
    cmd[2] = PathEmpty;
    cmd[3] = sizeof(empty);
    cmd[4] = IPC_Desc_StaticBuffer(sizeof(empty), 0);
    cmd[5] = (u32)empty;
    rc = mr_3ds_call_service(session->fs);
    if (R_FAILED(rc)) return rc;
    session->archive = cmd[2] | (u64)cmd[3] << 32;
    session->archived = true;
    return 0;
}

static Result open_file(Session *session, const char *name, u32 flags) {
    char path[PathSize];
    unsigned size = 0;
    path[size++] = '/';
    for (; *name; ++name) {
        if (size + 1 >= PathSize) return -1;
        path[size++] = *name;
    }
    path[size++] = 0;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0x802, 7, 2);
    cmd[1] = 0;
    cmd[2] = (u32)session->archive;
    cmd[3] = (u32)(session->archive >> 32);
    cmd[4] = PathAscii;
    cmd[5] = size;
    cmd[6] = flags;
    cmd[7] = 0;
    cmd[8] = IPC_Desc_StaticBuffer(size, 0);
    cmd[9] = (u32)path;
    Result rc = mr_3ds_call_service(session->fs);
    if (R_SUCCEEDED(rc)) session->file = cmd[3];
    return rc;
}

static Result file_command(Handle file, u32 header, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = header;
    cmd[1] = a; cmd[2] = b; cmd[3] = c; cmd[4] = d; cmd[5] = e; cmd[6] = f;
    return mr_3ds_call_service(file);
}

static void close_session(Session *session) {
    if (session->file) {
        file_command(session->file, IPC_MakeHeader(0x808, 0, 0), 0, 0, 0, 0, 0, 0);
        svcCloseHandle(session->file);
    }
    if (session->archived) {
        u32 *cmd = getThreadCommandBuffer();
        cmd[0] = IPC_MakeHeader(0x80e, 2, 0);
        cmd[1] = (u32)session->archive;
        cmd[2] = (u32)(session->archive >> 32);
        mr_3ds_call_service(session->fs);
    }
    if (session->fs) svcCloseHandle(session->fs);
}

static int read_file(void *context, const char *name, void *data, unsigned capacity) {
    (void)context;
    Session session = {0};
    int result = MR_STORAGE_UNAVAILABLE;
    if (R_SUCCEEDED(open_session(&session))) {
        result = MR_STORAGE_MISSING;
        if (R_SUCCEEDED(open_file(&session, name, OpenRead))) {
            result = MR_STORAGE_UNAVAILABLE;
            if (R_SUCCEEDED(file_command(session.file, IPC_MakeHeader(0x802, 3, 2), 0, 0, capacity,
                                         IPC_Desc_Buffer(capacity, IPC_BUFFER_W), (u32)data, 0)))
                result = (int)getThreadCommandBuffer()[2];
        }
    }
    close_session(&session);
    return result;
}

static bool write_file(void *context, const char *name, const void *data, unsigned size) {
    (void)context;
    Session session = {0};
    bool written = R_SUCCEEDED(open_session(&session)) &&
        R_SUCCEEDED(open_file(&session, name, OpenRead | OpenWrite | OpenCreate)) &&
        R_SUCCEEDED(file_command(session.file, IPC_MakeHeader(0x805, 2, 0), size, 0, 0, 0, 0, 0)) &&
        R_SUCCEEDED(file_command(session.file, IPC_MakeHeader(0x803, 4, 2), 0, 0, size, WriteFlush,
                                 IPC_Desc_Buffer(size, IPC_BUFFER_R), (u32)data)) &&
        getThreadCommandBuffer()[2] == size;
    if (written) {
        // Save data changes are journaled until committed, the title's
        // pending writes included.
        file_command(session.file, IPC_MakeHeader(0x808, 0, 0), 0, 0, 0, 0, 0, 0);
        svcCloseHandle(session.file);
        session.file = 0;
        u32 *cmd = getThreadCommandBuffer();
        cmd[0] = IPC_MakeHeader(0x80d, 5, 4);
        cmd[1] = (u32)session.archive;
        cmd[2] = (u32)(session.archive >> 32);
        cmd[3] = CommitSaveData;
        cmd[4] = cmd[5] = 0;
        cmd[6] = IPC_Desc_Buffer(0, IPC_BUFFER_R);
        cmd[7] = 0;
        cmd[8] = IPC_Desc_Buffer(0, IPC_BUFFER_W);
        cmd[9] = 0;
        written = R_SUCCEEDED(mr_3ds_call_service(session.fs));
    }
    close_session(&session);
    return written;
}

mr_storage_driver mr_3ds_storage_driver(void) {
    return (mr_storage_driver){0, read_file, write_file};
}
