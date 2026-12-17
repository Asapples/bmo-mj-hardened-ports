#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <map>
#include <cstddef>
using DWORD = unsigned;
inline constexpr unsigned MEM_RESERVE=1,MEM_COMMIT=2,MEM_RELEASE=4,PAGE_READWRITE=3,PAGE_READONLY=1;
inline std::map<void*,size_t> allocations;
inline void* VirtualAlloc(void*,size_t size,unsigned,unsigned) {
    void* p=mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(p==MAP_FAILED)return nullptr;
    allocations[p]=size;return p;
}
inline bool VirtualFree(void* p,size_t,unsigned) {
    auto i=allocations.find(p);if(i==allocations.end())return false;
    const auto n=i->second;allocations.erase(i);return munmap(p,n)==0;
}
inline bool VirtualProtect(void* p,size_t size,unsigned mode,DWORD* old) {
    if(old)*old=PAGE_READWRITE;
    return mprotect(p,size,mode==PAGE_READONLY?PROT_READ:PROT_READ|PROT_WRITE)==0;
}
#endif
