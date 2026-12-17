// Included only in the prepared friend service. MK8 keeps its own NEX room lookup.
#pragma once
#include <stddef.h>

extern const uint8_t g_user_id[16];

// MK8 4.0.1 nn::friends::Friend and FriendPresence getters use these offsets.
typedef struct {
    uint8_t uid[16];
    uint64_t account;
    char nickname[0x21];
    uint8_t padding[7];
    uint8_t presence_uid[16];
    uint64_t last_online;
    uint32_t status;
    uint8_t same_game, reserved[3], app_values[0xc0];
    uint8_t favorite, flags[7], valid, tail[0xd7];
} Mk8GuestFriend;
_Static_assert(sizeof(Mk8GuestFriend)==0x200 && offsetof(Mk8GuestFriend,valid)==0x128 &&
               offsetof(Mk8GuestFriend,status)==0x58 && offsetof(Mk8GuestFriend,app_values)==0x60,
               "Unexpected MK8 friend record layout");

static void write_friend(void *dst, const Mk8Friend *entry) {
    Mk8GuestFriend record={0};
    if (entry) {
        memcpy(record.uid,g_user_id,sizeof record.uid);
        memcpy(record.presence_uid,g_user_id,sizeof record.presence_uid);
        record.account=entry->pid;
        size_t n=strlen(entry->name);
        if (n>32) {
            n=32;
            while (n && ((uint8_t)entry->name[n]&0xc0)==0x80) --n;
        }
        memcpy(record.nickname,entry->name,n);
        record.status=entry->presence>0 ? (uint32_t)entry->presence : 0;
        record.same_game=entry->same_game;
        memcpy(record.app_values,entry->app_values,sizeof record.app_values);
        record.favorite=entry->favorite;
        record.valid=1;
    }
    memcpy(dst,&record,sizeof record);
}

// 10100/10101 order their input as offset, padding, Uid, SizedFriendFilter, PID.
// 10102 instead receives an ordered pointer buffer of IDs and starts with the Uid.
static bool mk8_friend_request(IpcReq *req,IpcResp *resp) {
    if (req->cmd<10100 || req->cmd>10102) return false;
    bool ids=req->cmd==10100, lookup=req->cmd==10102;
    IpcBuf output=ids ? req->c[0] : req->b[0];
    IpcBuf input=req->x[0];
    size_t stride=ids ? sizeof(uint64_t) : sizeof(Mk8GuestFriend);
    int32_t offset=0;
    uint32_t presence_filter=0;
    const uint8_t *filter=NULL;
    resp->result=FRIEND_RESULT(2); // InvalidArgument
    if (!req->data || req->data_size<(lookup ? 24u : 48u) ||
        memcmp(req->data+(lookup ? 0 : 8),g_user_id,16) ||
        !(ids ? req->nc : req->nb) || (output.size && !output.addr) || output.size%stride) return true;
    if (lookup) {
        if (!req->nx || (input.size && !input.addr) || input.size%8 ||
            input.size/8>300 || input.size/8>output.size/stride) return true;
    } else {
        memcpy(&offset,req->data,4);
        filter=req->data+24;
        memcpy(&presence_filter,filter,4);
        if (offset<0 || presence_filter>3) return true;
        // MK8 requests no play-history filter. The social API supplies current presence only.
        if (filter[6] || filter[7]) return true;
    }

    Mk8Social *state=calloc(1,sizeof *state);
    resp->result=FRIEND_RESULT(6); // InternetRequestDenied
    if (!state) return true;
    kernel_host_wait_begin();
    bool ok=mk8_read_native_friends(state);
    kernel_host_wait_end();
    if (ok) {
        uint8_t *dst=(uint8_t *)(uintptr_t)output.addr;
        if (lookup) {
            const uint8_t *keys=(const uint8_t *)(uintptr_t)input.addr;
            for (size_t i=0;i<input.size/8;++i) {
                uint64_t key;
                memcpy(&key,keys+i*8,8);
                const Mk8Friend *match=NULL;
                for (int j=0;j<state->count;++j)
                    if (state->friends[j].pid==key) { match=&state->friends[j]; break; }
                write_friend(dst+i*stride,match);
            }
        } else {
            uint32_t count=0;
            for (int i=0;i<state->count && count<output.size/stride;++i) {
                const Mk8Friend *f=&state->friends[i];
                if ((presence_filter==1 && f->presence!=1) || (presence_filter==2 && f->presence!=2) ||
                    (presence_filter==3 && f->presence<=0) || (filter[4] && !f->favorite) ||
                    (filter[5] && !f->same_game)) continue;
                if (offset) { --offset; continue; }
                if (ids) memcpy(dst+count*stride,&f->pid,8);
                else write_friend(dst+count*stride,f);
                ++count;
            }
            memcpy(resp->data,&count,4);
            resp_size(resp,4);
        }
        resp->result=0;
    }
    free(state);
    return true;
}
