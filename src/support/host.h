// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "sanity.h"

// ftlc is written for Linux's interfaces. Its own runtime has them on every system; this is what macOS lacks when Clang
// builds ftlc (docs/build.md).
#if defined(__APPLE__) && !defined(__FTLC__)
#include <mach-o/dyld.h>
#include <sched.h>
#include <setjmp.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include <cerrno>
#include <cstdlib>

#define st_mtim st_mtimespec
#define st_ctim st_ctimespec
#define MADV_HUGEPAGE MADV_NORMAL
// macOS's setjmp saves the signal mask, with two system calls; ftlc's runtime and Linux do not save it.
#undef setjmp
#undef longjmp
#define setjmp _setjmp
#define longjmp _longjmp
#define __builtin_ia32_pause() __builtin_arm_yield()

struct cpu_set_t {
    unsigned long bits[16];
};
inline int sched_getaffinity(int, unsigned long, cpu_set_t*) { return errno = ENOSYS, -1; }

namespace Ftl {
inline const char* self_exe() {
    static const char* const path = [] {
        static char raw[4096];
        std::uint32_t size = sizeof raw;
        if (_NSGetExecutablePath(raw, &size) != 0) return "";
        const char* real = realpath(raw, nullptr);
        return real ? real : raw;
    }();
    return path;
}
}
#else
namespace Ftl {
inline const char* self_exe() { return "/proc/self/exe"; }
}
#endif
