#include "guest_memory.hpp"
#include "process_linux.hpp"
#include <modrelay/memory_bus.hpp>
#include <modrelay/profile.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <array>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <thread>
#include <cstdlib>

namespace {
constexpr char id[]="modrelay-linux-fixture";
constexpr char json[]=R"({"schema":1,"id":"modrelay-linux-fixture","title":"Linux fixture","version":"test","loopback":true,"tabs":[]})";
struct Fixture {
    modrelay::SharedBus<128> bus;
    mr_config_bus config;
    alignas(4096) mr_profile_header profile;
    char text[sizeof(json)];
};
Fixture* fixture(){
    void* memory=mmap(nullptr,sizeof(Fixture),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(memory==MAP_FAILED)return nullptr;
    auto* value=new(memory) Fixture{};
    value->profile={{MR_PROFILE_MAGIC_0,MR_PROFILE_MAGIC_1},MR_PROFILE_ABI,mr_config_hash(id),sizeof(json)};
    std::memcpy(value->text,json,sizeof(json));
    mr_config_init(&value->config,id);
    mr_config_define(&value->config,"test.toggle",MR_CONFIG_BOOL,mr_config_bool(false));
    mr_config_seal(&value->config);
    value->bus.initialize(id,1);
    constexpr std::array<unsigned char,5> data{0,255,17,0,128};
    value->bus.send(3,data.data(),data.size());
    // The embedded JSON is genuinely read-only in the target process.
    mprotect(&value->profile,4096,PROT_READ);
    return value;
}
// One byte through a pipe.
bool put(int fd,char byte){return write(fd,&byte,1)==1;}

bool apply(Fixture* value){
    mr_config_value setting{};
    auto* slot=&value->config.slots[0];
    if(mr_config_take(slot,&setting))mr_config_publish(slot,setting);
    return slot->applied.boolean!=0;
}
}
int main(int argc,char** argv){
    if(argc>1){
        if(std::strcmp(argv[1],"--hold") || (argc>2 && (argc!=4 ||
            std::strcmp(argv[2],"two words") || std::strcmp(argv[3],"$literal"))))return 2;
        auto* value=fixture();if(!value)return 3;
        const char* seconds=std::getenv("MODRELAY_FIXTURE_SECONDS");
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(seconds?std::atoi(seconds):30);
        while(std::chrono::steady_clock::now()<deadline){apply(value);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        return 0;
    }
    int commands[2],replies[2];if(pipe(commands)||pipe(replies))return 1;
    const auto child=fork();if(child<0)return 2;
    if(child==0){
        close(commands[1]);close(replies[0]);auto* value=fixture();if(!value)_exit(3);
        if(!put(replies[1],'Y'))_exit(4);
        char command;
        while(read(commands[0],&command,1)==1){
            char answer='N';
            if(command=='A'){
                mr_message message{};std::array<unsigned char,128> payload{};
                const bool got=value->bus.receive(0,0,message,payload.data(),payload.size())==modrelay::TransferStatus::ok;
                answer=apply(value) && got && message.peer==22 && message.kind==9 && message.size==5 && payload[1]==255?'Y':'N';
            }else if(command=='R'){
                auto* next=fixture();munmap(value,sizeof(Fixture));value=next;answer=value?'Y':'N';
            }else if(command=='Q')break;
            if(!put(replies[1],answer))break;
        }
        _exit(0);
    }
    close(commands[0]);close(replies[1]);
    struct Cleanup{pid_t pid;int fd;~Cleanup(){if(pid>0){put(fd,'Q');close(fd);waitpid(pid,nullptr,0);}}}cleanup{child,commands[1]};
    char reply{};if(read(replies[0],&reply,1)!=1||reply!='Y')return 4;
    using namespace modrelay::host;
    if(!select_guest_process(child))return 5;
    GuestMemory memory;const std::atomic<bool> cancel{false};
    const auto found=memory.find(mr_config_hash(id),cancel);
    if(!found || !found->profile || *found->profile!=json)return 6;
    Frame frame;
    if(!memory.read(*found,0,frame)||frame.message.kind!=3 ||frame.bytes!=std::vector<uint8_t>({0,255,17,0,128}))return 7;
    if(!memory.write(*found,0,22,9,frame.bytes) ||
       !memory.request(*found,mr_config_hash("test.toggle"),MR_CONFIG_BOOL,mr_config_bool(true)))return 8;
    if(!put(commands[1],'A')||read(replies[0],&reply,1)!=1||reply!='Y')return 9;
    mr_config_value applied{};
    if(!memory.applied(*found,mr_config_hash("test.toggle"),MR_CONFIG_BOOL,applied)||!applied.boolean)return 10;
    if(!put(commands[1],'R')||read(replies[0],&reply,1)!=1||reply!='Y')return 11;
    if(memory.attached(*found))return 12;
    const auto reloaded=memory.find(mr_config_hash(id),cancel);
    if(!reloaded || reloaded->messages==found->messages)return 13;
    if(!put(commands[1],'Q'))return 14;
    waitpid(child,nullptr,0);
    cleanup.pid=-1;close(commands[1]);cleanup.fd=-1;
    if(guest_alive()||memory.attached(*reloaded)||memory.write(*reloaded,0,22,9,frame.bytes))return 14;
    std::puts("Linux remote buses, read-only JSON, configuration, reload and process exit: OK");
    return 0;
}
