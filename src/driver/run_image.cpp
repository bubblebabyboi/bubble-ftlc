// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// ftlc run on a Mac: start a program from memory. macOS examines every new executable file at its first start, which
// takes 100 ms and more, and a program that was just compiled is always new. So ftlc starts itself again, and that
// process puts the program in its memory, as the system's loader would, and calls it.
//
// This handles what src/os/macos/macho.cpp writes. A program with anything else in it is started from its file: one that
// uses other libraries, one whose functions the system has to find by name, and one compiled with -g, so that a debugger
// and crash reports know its lines.

#if defined(__APPLE__) && !defined(__FTLC__)
#include <dlfcn.h>
#include <fcntl.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/loader.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace RunImage {
using namespace Ftl;

constexpr const char* variable = "FTLC_RUN_IMAGE";
constexpr const char* setting = "FTLC_RUN_MEMORY";

#if defined(__APPLE__) && !defined(__FTLC__)
const char* image_path;

// The program's own path, not ftlc's.
int executable_path(char* buf, u32* size) {
    const usize n = std::strlen(image_path) + 1;
    if (*size < n) return *size = u32(n), -1;
    std::memcpy(buf, image_path, n);
    return 0;
}

struct Image {
    StringView file;
    char* at = nullptr;
    usize size = 0;
    u64 base = 0;
    Vec<const segment_command_64*> segs;

    bool in_file(u64 off, u64 n) const { return off <= file.size() && n <= file.size() - off; }

    // The place of a pointer in a segment, or null.
    char* slot(usize seg, u64 off) const {
        if (seg >= segs.size() || segs[seg]->vmaddr < base || off > segs[seg]->vmsize || segs[seg]->vmsize - off < 8 || !(segs[seg]->initprot & VM_PROT_WRITE))
            return nullptr;
        return at + (segs[seg]->vmaddr - base) + off;
    }

    // The two small languages of <mach-o/loader.h> that say which pointers to adjust, and which to look up.
    bool fix(u32 from, u32 n, bool bind) {
        if (!in_file(from, n)) return false;
        const char *p = file.data() + from, *end = p + n;
        auto uleb = [&] {
            u64 v = 0;
            for (u32 s = 0; p < end; s += 7) {
                u8 b = u8(*p++);
                if (s < 64) v |= u64(b & 127) << s;
                if (b < 128) break;
            }
            return v;
        };
        usize seg = 0;
        u64 off = 0;
        void* target = nullptr;
        auto one = [&](u64 skip) {
            char* s = slot(seg, off);
            if (!s) return false;
            u64 v;
            std::memcpy(&v, s, 8);
            v = bind ? reinterpret_cast<u64>(target) : v - base + reinterpret_cast<u64>(at);
            std::memcpy(s, &v, 8);
            off += 8 + skip;
            return true;
        };
        auto many = [&](u64 count, u64 skip) {
            if (count > size / 8) return false;
            while (count--)
                if (!one(skip)) return false;
            return true;
        };
        while (p < end) {
            const u8 op = u8(*p) & 0xF0, imm = u8(*p) & 0x0F;
            ++p;
            if (bind) {
                switch (op) {
                case BIND_OPCODE_DONE: return true;
                case BIND_OPCODE_SET_DYLIB_ORDINAL_IMM:
                    if (imm != 1) return false;
                    break;
                case BIND_OPCODE_SET_DYLIB_ORDINAL_ULEB:
                    if (uleb() != 1) return false;
                    break;
                case BIND_OPCODE_SET_SYMBOL_TRAILING_FLAGS_IMM: {
                    const char* stop = static_cast<const char*>(std::memchr(p, 0, usize(end - p)));
                    if (imm || !stop || *p != '_') return false;
                    target = std::strcmp(p, "__NSGetExecutablePath") == 0 ? reinterpret_cast<void*>(executable_path)
                                                                        : dlsym(RTLD_DEFAULT, p + 1);
                    if (!target) return false;
                    p = stop + 1;
                    break;
                }
                case BIND_OPCODE_SET_TYPE_IMM:
                    if (imm != BIND_TYPE_POINTER) return false;
                    break;
                case BIND_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB: seg = imm, off = uleb(); break;
                case BIND_OPCODE_ADD_ADDR_ULEB: off += uleb(); break;
                case BIND_OPCODE_DO_BIND:
                    if (!target || !one(0)) return false;
                    break;
                default: return false;
                }
                continue;
            }
            switch (op) {
            case REBASE_OPCODE_DONE: return true;
            case REBASE_OPCODE_SET_TYPE_IMM:
                if (imm != REBASE_TYPE_POINTER) return false;
                break;
            case REBASE_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB: seg = imm, off = uleb(); break;
            case REBASE_OPCODE_ADD_ADDR_ULEB: off += uleb(); break;
            case REBASE_OPCODE_ADD_ADDR_IMM_SCALED: off += imm * 8; break;
            case REBASE_OPCODE_DO_REBASE_IMM_TIMES:
                if (!many(imm, 0)) return false;
                break;
            case REBASE_OPCODE_DO_REBASE_ULEB_TIMES:
                if (!many(uleb(), 0)) return false;
                break;
            case REBASE_OPCODE_DO_REBASE_ADD_ADDR_ULEB:
                if (!one(uleb())) return false;
                break;
            case REBASE_OPCODE_DO_REBASE_ULEB_TIMES_SKIPPING_ULEB: {
                u64 count = uleb(), skip = uleb();
                if (!many(count, skip)) return false;
                break;
            }
            default: return false;
            }
        }
        return true;
    }

    // The address of the program's start, or null when this program has to be started from its file.
    void* load() {
        mach_header_64 h;
        if (file.size() < sizeof h) return nullptr;
        std::memcpy(&h, file.data(), sizeof h);
        if (h.magic != MH_MAGIC_64 || h.cputype != CPU_TYPE_ARM64 || h.filetype != MH_EXECUTE || !(h.flags & MH_PIE)
            || !in_file(sizeof h, h.sizeofcmds))
            return nullptr;
        const dyld_info_command* info = nullptr;
        const entry_point_command* entry = nullptr;
        u64 top = 0;
        usize libraries = 0;
        for (usize k = 0, off = sizeof h; k < h.ncmds; ++k) {
            const auto* c = reinterpret_cast<const load_command*>(file.data() + off);
            if (!in_file(off, sizeof *c) || c->cmdsize < sizeof *c || !in_file(off, c->cmdsize)) return nullptr;
            off += c->cmdsize;
            switch (c->cmd) {
            case LC_SEGMENT_64: {
                const auto* s = reinterpret_cast<const segment_command_64*>(c);
                if (c->cmdsize < sizeof *s || c->cmdsize < sizeof *s + s->nsects * sizeof(section_64)
                    || !in_file(s->fileoff, s->filesize) || s->filesize > s->vmsize || s->vmsize > u64{1} << 36
                    || s->vmaddr > u64{1} << 48)
                    return nullptr;
                const auto* sec = reinterpret_cast<const section_64*>(s + 1);
                for (u32 i = 0; i < s->nsects; ++i)
                    if (u32 t = sec[i].flags & SECTION_TYPE; t != S_REGULAR && t != S_ZEROFILL) return nullptr;
                segs.push_back(s);
                if (std::strncmp(s->segname, "__PAGEZERO", 16) == 0) break;
                if (std::strncmp(s->segname, "__TEXT", 16) == 0) base = s->vmaddr;
                top = max(top, s->vmaddr + s->vmsize);
                break;
            }
            case LC_DYLD_INFO_ONLY: info = reinterpret_cast<const dyld_info_command*>(c); break;
            case LC_MAIN: entry = reinterpret_cast<const entry_point_command*>(c); break;
            case LC_LOAD_DYLIB: {
                const auto* d = reinterpret_cast<const dylib_command*>(c);
                constexpr char system[] = "/usr/lib/libSystem.B.dylib";
                if (c->cmdsize < sizeof *d + sizeof system || d->dylib.name.offset > c->cmdsize - sizeof system || ++libraries > 1
                    || std::memcmp(reinterpret_cast<const char*>(c) + d->dylib.name.offset, system, sizeof system) != 0)
                    return nullptr;
                break;
            }
            case LC_SYMTAB: case LC_DYSYMTAB: case LC_LOAD_DYLINKER: case LC_UUID: case LC_BUILD_VERSION: case LC_CODE_SIGNATURE:
                break;
            default: return nullptr;
            }
        }
        if (!info || !entry || entry->stacksize || !base || top <= base || top - base > u64{1} << 36 || info->weak_bind_size
            || info->lazy_bind_size || info->export_size)
            return nullptr;
        size = top - base;
        void* m = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (m == MAP_FAILED) return nullptr;
        at = static_cast<char*>(m);
        for (const auto* s : segs)
            if (s->vmaddr >= base) std::memcpy(at + (s->vmaddr - base), file.data() + s->fileoff, s->filesize);
        if (!fix(info->rebase_off, info->rebase_size, false) || !fix(info->bind_off, info->bind_size, true)) return nullptr;
        void* start = nullptr;
        for (const auto* s : segs) {
            if (s->vmaddr < base) continue;
            char* p = at + (s->vmaddr - base);
            const bool code = s->initprot & VM_PROT_EXECUTE;
            // SG_READ_ONLY: constants with addresses in them.
            const int prot = code ? PROT_READ | PROT_EXEC
                : !(s->initprot & VM_PROT_WRITE) || (s->flags & SG_READ_ONLY) ? PROT_READ : PROT_READ | PROT_WRITE;
            if (mprotect(p, s->vmsize, prot) != 0) return nullptr;
            if (code) sys_icache_invalidate(p, s->vmsize);
            if (code && entry->entryoff >= s->fileoff && entry->entryoff - s->fileoff < s->filesize)
                start = p + (entry->entryoff - s->fileoff);
        }
        return start;
    }
};

// First thing in main(): become the program that `variable` names, if there is one.
void begin(int argc, char** argv, char** apple) {
    const char* named = std::getenv(variable);
    if (!named || !*named) return;
    // "<descriptor> <path>": the descriptor holds the lock that keeps other processes from removing the program.
    char* rest;
    const long lock = std::strtol(named, &rest, 10);
    static char path[4096];
    if (rest == named || *rest != ' ' || std::strlen(rest + 1) >= sizeof path) {
        std::fprintf(stderr, "ftlc: error: %s is for ftlc's own use\n", variable);
        _exit(1);
    }
    std::strcpy(path, rest + 1);
    unsetenv(variable);
    image_path = path;
    const char* v = std::getenv(setting);
    const bool trace = v && std::strcmp(v, "trace") == 0;
    struct stat st;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0) {
        void* m = mmap(nullptr, usize(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
        if (m != MAP_FAILED) {
            void* start;
            {
                Image image;
                image.file = StringView(static_cast<const char*>(m), usize(st.st_size));
                start = image.load();
                if (!start && image.at) munmap(image.at, image.size);
            }
            munmap(m, usize(st.st_size));
            if (start) {
                close(fd);
                if (lock >= 0) close(int(lock));
                if (trace) std::fprintf(stderr, "ftlc: run: from memory\n");
                _exit(reinterpret_cast<int (*)(int, char**, char**, char**)>(start)(argc, argv, environ, apple));
            }
        }
    }
    if (fd >= 0) close(fd);
    if (lock >= 0) fcntl(int(lock), F_SETFD, FD_CLOEXEC);
    if (trace) std::fprintf(stderr, "ftlc: run: from its file\n");
    execv(path, argv);
    std::fprintf(stderr, "ftlc: error: cannot run '%s': %s\n", path, std::strerror(errno));
    _exit(1);
}

// What to start for a program: ftlc, which `begin` turns into the program, or the program's file. `lock` is the
// descriptor of its lock, if it has one.
const char* to_start(const String& exe, int lock = -1) {
    if (const char* v = std::getenv(setting); v && std::strcmp(v, "0") == 0) return exe.c_str();
    if (lock >= 0) fcntl(lock, F_SETFD, 0);
    const String path = exe[0] == '/' ? exe : current_dir() + "/" + exe;
    setenv(variable, (std::to_string(lock) + " " + path).c_str(), 1);
    return self_exe();
}
#else
void begin(int, char**, char**) {}
const char* to_start(const String& exe, int = -1) { return exe.c_str(); }
#endif

}
