#ifndef MODRELAY_3DS_SERVICE_H
#define MODRELAY_3DS_SERVICE_H

/* System service sessions shared by the 3DS backend files. */
#include <3ds/types.h>

/* Sends the thread's command buffer; returns the IPC or the service result. */
Result mr_3ds_call_service(Handle service);
/* A session to the service manager, registered for this process. */
Result mr_3ds_open_srv(Handle *srv);
Result mr_3ds_get_service(Handle srv, Handle *service, const char *name);

#endif
