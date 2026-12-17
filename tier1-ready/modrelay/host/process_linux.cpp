#include "process_linux.hpp"
#include <atomic>
#include <fstream>
#include <sstream>
#include <fcntl.h>
#include <poll.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

namespace modrelay::host {
namespace {
std::atomic<uint32_t> target{};
int pidfd = -1;
std::string identity;
std::string start_time(uint32_t pid) {
    std::ifstream file("/proc/"+std::to_string(pid)+"/stat");
    std::string line;std::getline(file,line);
    const auto end=line.rfind(')');
    if(end==std::string::npos)return {};
    std::istringstream fields(line.substr(end+2));std::string value;
    for(int field=3;field<=22;++field)if(!(fields>>value))return {};
    return value;
}
}
bool guest_selected() { return target.load()!=0; }
uint32_t guest_process() { const auto pid=target.load();return pid?pid:static_cast<uint32_t>(getpid()); }
bool guest_alive() {
    if(!target.load())return true;
    if(pidfd>=0){pollfd fd{pidfd,POLLIN,0};return poll(&fd,1,0)==0;}
    return !identity.empty() && start_time(guest_process())==identity;
}
bool select_guest_process(uint32_t pid) {
    const auto actual=pid?pid:static_cast<uint32_t>(getpid());
    const auto stamp=start_time(actual);
    if(stamp.empty())return false;
    const int memory=open(("/proc/"+std::to_string(actual)+"/mem").c_str(),O_RDWR|O_CLOEXEC);
    if(memory<0)return false;
    close(memory);
    int next=-1;
#ifdef SYS_pidfd_open
    next=static_cast<int>(syscall(SYS_pidfd_open,actual,0));
#endif
    pollfd state{next,POLLIN,0};
    if(start_time(actual)!=stamp || (next>=0 && poll(&state,1,0)!=0)){if(next>=0)close(next);return false;}
    if(pidfd>=0)close(pidfd);
    pidfd=next;identity=stamp;target=pid;
    return true;
}
bool linux_read(uintptr_t address, void* out, size_t size) {
    if(!guest_alive())return false;
    iovec local{out,size},remote{reinterpret_cast<void*>(address),size};
    return process_vm_readv(guest_process(),&local,1,&remote,1,0)==static_cast<ssize_t>(size);
}
bool linux_write(uintptr_t address, const void* data, size_t size) {
    if(!guest_alive())return false;
    iovec local{const_cast<void*>(data),size},remote{reinterpret_cast<void*>(address),size};
    return process_vm_writev(guest_process(),&local,1,&remote,1,0)==static_cast<ssize_t>(size);
}
std::vector<ProcessRegion> linux_regions() {
    std::vector<ProcessRegion> result;
    if(!guest_alive())return result;
    std::ifstream maps("/proc/"+std::to_string(guest_process())+"/maps");
    std::string line;
    while(std::getline(maps,line)){
        std::istringstream fields(line);std::string range,mode,offset,device,inode,path;
        if(!(fields>>range>>mode>>offset>>device>>inode))continue;
        std::getline(fields,path);
        if(mode.size()<4 || mode[0]!='r' || mode[2]=='x' || path.find("[vvar")!=std::string::npos ||
           path.find("[vsyscall]")!=std::string::npos ||
           (mode[1]!='w' && path.find(".so")!=std::string::npos))continue;
        try{
            const auto split=range.find('-');
            const auto start=std::stoull(range.substr(0,split),nullptr,16);
            const auto end=std::stoull(range.substr(split+1),nullptr,16);
            if(start<end)result.push_back({start,end,mode[1]=='w'});
        }catch(...){}
    }
    return result;
}
}
