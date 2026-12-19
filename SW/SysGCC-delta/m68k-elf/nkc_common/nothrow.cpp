// C++ support for programs built with -fno-exceptions (NKC / JADOS)
//
// libstdc++ reports errors (e.g. std::vector / std::string length errors, out of memory
// in operator new) by throwing exceptions. Its throw helpers pull in the complete
// exception handling (unwinder, RTTI, demangler, ...) = approx. 80 KB.
// Programs built with -fno-exceptions can not catch these exceptions anyway, so the
// helpers below stop the program instead. Being part of libnkc (searched before
// libstdc++) they replace the libstdc++ versions.
#include <cstdlib>
#include <cstddef>
#include <new>

namespace std {
  void __throw_bad_alloc()                         { abort(); }
  void __throw_bad_cast()                          { abort(); }
  void __throw_bad_typeid()                        { abort(); }
  void __throw_bad_exception()                     { abort(); }
  void __throw_bad_function_call()                 { abort(); }
  void __throw_logic_error(const char*)            { abort(); }
  void __throw_domain_error(const char*)           { abort(); }
  void __throw_invalid_argument(const char*)       { abort(); }
  void __throw_length_error(const char*)           { abort(); }
  void __throw_out_of_range(const char*)           { abort(); }
  void __throw_runtime_error(const char*)          { abort(); }
  void __throw_range_error(const char*)            { abort(); }
  void __throw_overflow_error(const char*)         { abort(); }
  void __throw_underflow_error(const char*)        { abort(); }
}

// operator new / delete without exceptions (abort if out of memory)
void* operator new(std::size_t n)                  { void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
void* operator new[](std::size_t n)                { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept   { return malloc(n ? n : 1); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return malloc(n ? n : 1); }
void  operator delete(void* p) noexcept            { free(p); }
void  operator delete[](void* p) noexcept          { free(p); }
void  operator delete(void* p, const std::nothrow_t&) noexcept   { free(p); }
void  operator delete[](void* p, const std::nothrow_t&) noexcept { free(p); }
