#include <modrelay/switch.hpp>

extern "C" void modrelay_main(void*, void*);
extern "C" [[noreturn]] void modrelay_exception_entry();

extern "C" void exl_main(void* first, void* second) { modrelay_main(first, second); }
extern "C" [[noreturn]] void exl_exception_entry() { modrelay_exception_entry(); }
