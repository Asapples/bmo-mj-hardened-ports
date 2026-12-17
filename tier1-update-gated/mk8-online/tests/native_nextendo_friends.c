#include "hle.h"
#include "ipc.h"
#include "../runtime/mk8/net/social.h"
#include <assert.h>
#define FRIEND_RESULT(d) MAKE_RESULT(121,d)
#include "../runtime/mk8/net/friend_service.h"

const uint8_t g_user_id[16]={17};
static bool available=true;
void kernel_host_wait_begin(void) {}
void kernel_host_wait_end(void) {}
bool mk8_read_native_friends(Mk8Social *out) {
    if (!available) return false;
    out->friends[0]=(Mk8Friend){.pid=11,.name="Offline"};
    out->friends[1]=(Mk8Friend){.pid=22,.name="Host",.presence=2,.favorite=true,
                               .same_game=true,.app_values="mode\0room"};
    out->friends[2]=(Mk8Friend){.pid=33,.name="Other title",.presence=2};
    out->count=3;
    return true;
}

int main(void) {
    uint8_t data[48]={0}, records[2][0x200];
    memcpy(data+8,g_user_id,16);
    IpcReq req={.cmd=10101,.data=data,.data_size=sizeof data,.nb=1};
    req.b[0]=(IpcBuf){(uintptr_t)records,sizeof records};
    IpcResp resp={0};
    data[29]=1; // same title only
    assert(mk8_friend_request(&req,&resp) && !resp.result && resp.data[0]==1);
    assert(records[0][0x10]==22 && !strcmp((char *)records[0]+0x18,"Host"));
    assert(records[0][0x58]==2 && records[0][0x5c] && records[0][0x120] && records[0][0x128]);
    assert(!memcmp(records[0]+0x60,"mode\0room",10));

    uint64_t keys[2]={0,0};
    req.cmd=10100; req.nc=1;
    req.c[0]=(IpcBuf){(uintptr_t)keys,sizeof keys};
    data[29]=0; data[0]=1;
    assert(mk8_friend_request(&req,&resp) && !resp.result && resp.data[0]==2);
    assert(keys[0]==22 && keys[1]==33);
    data[0]=4;
    assert(mk8_friend_request(&req,&resp) && !resp.result && !resp.data[0]);

    req.cmd=10102; req.nx=1;
    req.x[0]=req.c[0];
    keys[0]=44; keys[1]=11;
    memcpy(data,g_user_id,16);
    memset(records,0xff,sizeof records);
    assert(mk8_friend_request(&req,&resp) && !resp.result);
    assert(!records[0][0x128] && !records[0][0x10]);
    assert(records[1][0x128] && records[1][0x10]==11 && !records[1][0x58]);
    req.b[0].size=0x1ff;
    assert(mk8_friend_request(&req,&resp) && resp.result==FRIEND_RESULT(2));
    req.b[0].size=sizeof records;
    data[0]++;
    assert(mk8_friend_request(&req,&resp) && resp.result==FRIEND_RESULT(2));
    data[0]--;
    available=false;
    assert(mk8_friend_request(&req,&resp) && resp.result==FRIEND_RESULT(6));
    req.cmd=0;
    assert(!mk8_friend_request(&req,&resp));
}
