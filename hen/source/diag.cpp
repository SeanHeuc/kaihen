// SPDX-License-Identifier: GPL-2.0-only
// (nx2 fork, diagnostics) diag.hpp
#include "diag.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <kaihen/patch.h>

#include "log.hpp"
#include "../../common/sd_writer.hpp"
#include "../../layeredfs/usb_mailbox.hpp"

namespace {

using LayeredFs::ReadDiag;
using LayeredFs::ReadDiagSlot;

constexpr char HeartbeatPath[] = "/kaihen/heartbeat.txt";
/// The file starts anew past this size (about six hours of lines at 5 s).
constexpr u64 HeartbeatMaxSize = 0x80000;
/// A read in flight for this long is written.
constexpr u64 SlowReadNs = 1000000000ull;
constexpr size_t ThreadStackSize = 0x8000;

Handle g_fs_root = INVALID_HANDLE;
u64 g_interval_ns = 0;
bool g_reads_wanted = false;
bool g_started = false;
Thread g_thread = {};
alignas(0x1000) u8 g_stack[ThreadStackSize] = {};

// The notes: set by HEN's main thread, read by the heartbeat.
Service* g_ro = nullptr;
Handle g_fs_process = INVALID_HANDLE;
u64 g_notes = 0;  // (written last: non-zero means the two above are set)

u64 toMs(u64 ticks) { return armTicksToNs(ticks) / 1000000; }

size_t add(char* text, size_t length, size_t capacity, const char* format, ...)
    __attribute__((format(printf, 4, 5)));
size_t add(char* text, size_t length, size_t capacity, const char* format, ...) {
    if (length >= capacity) return length;
    va_list args;
    va_start(args, format);
    const int made = std::vsnprintf(text + length, capacity - length, format, args);
    va_end(args);
    if (made <= 0) return length;
    const size_t room = capacity - length - 1;
    return length + (static_cast<size_t>(made) < room ? static_cast<size_t>(made) : room);
}

/// The resident's notes, as text after the heartbeat's own.
size_t describeReads(char* text, size_t length, size_t capacity) {
    const u64 address = __atomic_load_n(&g_notes, __ATOMIC_ACQUIRE);
    if (!address) {
        if (g_reads_wanted)
            length = add(text, length, capacity, "; reads: not set up yet (no game with mods started)");
        return length;
    }
    static ReadDiag notes;
    notes = {};
    const Result rc = ouncehenReadFsHeap(g_ro, g_fs_process, address, &notes, sizeof(notes));
    if (R_FAILED(rc) || notes.magic != LayeredFs::ReadDiagMagic)
        return add(text, length, capacity, "; reads: the notes could not be read (0x%x)", rc);
    length = add(text, length, capacity, "; reads %lu", notes.reads);
    if (notes.unslotted)
        length = add(text, length, capacity, " (+%lu not noted)", notes.unslotted);
    if (notes.worst_ticks)
        length = add(text, length, capacity, ", longest %lu ms (%s, offset 0x%lx, %lu bytes)",
                     toMs(notes.worst_ticks),
                     notes.worst_kind == LayeredFs::ReadDiagFile ? "a file of the card" : "the game's read",
                     notes.worst_offset, notes.worst_size);
    if (notes.failed)
        length = add(text, length, capacity,
                     "; FAILED reads %lu (the last: result 0x%lx, %s, offset 0x%lx, %lu bytes)",
                     notes.failed, notes.failed_result,
                     notes.failed_kind == LayeredFs::ReadDiagFile ? "a file of the card" : "the game's read",
                     notes.failed_offset, notes.failed_size);
    if (notes.reopened)
        length = add(text, length, capacity, "; the image's kept file opened again %lu times", notes.reopened);
    const u64 now = armGetSystemTick();
    unsigned in_flight = 0;
    for (const ReadDiagSlot& slot : notes.slots) {
        if (!slot.busy || !slot.start || now < slot.start) continue;
        in_flight++;
        const u64 age = now - slot.start;
        if (armTicksToNs(age) < SlowReadNs) continue;
        char name[LayeredFs::ReadDiagNameSize + 1];
        std::memcpy(name, slot.name, LayeredFs::ReadDiagNameSize);
        name[LayeredFs::ReadDiagNameSize] = 0;
        for (char& ch : name)
            if (ch && (ch < 0x20 || ch > 0x7e)) ch = '?';
        if (slot.busy == LayeredFs::ReadDiagFile)
            length = add(text, length, capacity,
                         "; IN FLIGHT %lu ms: file ...%s, offset 0x%lx, %lu bytes",
                         toMs(age), name, slot.offset, slot.size);
        else
            length = add(text, length, capacity,
                         "; IN FLIGHT %lu ms: the game's read, offset 0x%lx, %lu bytes",
                         toMs(age), slot.offset, slot.size);
    }
    return add(text, length, capacity, "; in flight now %u", in_flight);
}

/// Owns its own SD I/O, as the log's thread does: a write that never comes
/// back stops this thread only, and the file then ends at the stop.
void heartbeatMain(void*) {
    static char line[1024];
    u64 beat = 0;
    u64 last_ticks = 0, worst_ticks = 0;
    bool first = true;
    for (;;) {
        if (!first) svcSleepThread(g_interval_ns);
        const u64 frequency = armGetSystemTickFreq();
        const u64 uptime = frequency ? armGetSystemTick() / frequency : 0;
        size_t length = 0;
        if (first)
            length = add(line, length, sizeof(line),
                         "---- HEN started; a line every %lu s; reads %s ----\n",
                         static_cast<u64>(g_interval_ns / 1000000000ull), g_reads_wanted ? "on" : "off");
        first = false;
        length = add(line, length, sizeof(line),
                     "[t+%lus] beat %lu; the write before took %lu ms (longest %lu ms)",
                     uptime, beat, toMs(last_ticks), toMs(worst_ticks));
        length = describeReads(line, length, sizeof(line) - 1);
        line[length++] = '\n';
        beat++;

        const u64 start = armGetSystemTick();
        SdAppendFile file;
        Result rc = file.open(g_fs_root, HeartbeatPath, false);
        if (R_SUCCEEDED(rc) && file.size() > HeartbeatMaxSize) {
            file.close();
            rc = file.open(g_fs_root, HeartbeatPath, true);
        }
        if (R_SUCCEEDED(rc)) rc = file.write(line, length);
        if (R_SUCCEEDED(rc)) rc = file.flush();
        file.close();
        last_ticks = armGetSystemTick() - start;
        if (last_ticks > worst_ticks) worst_ticks = last_ticks;
    }
}

} // namespace

namespace Diag {

void configure(Handle fs_root, u32 heartbeat_seconds, bool reads) {
    if (g_started || fs_root == INVALID_HANDLE || !heartbeat_seconds) return;
    g_fs_root = fs_root;
    g_interval_ns = static_cast<u64>(heartbeat_seconds) * 1000000000ull;
    g_reads_wanted = reads;
    const Result create = threadCreate(&g_thread, heartbeatMain, nullptr, g_stack,
                                       sizeof(g_stack), 0x2C, -2);
    const Result start = R_SUCCEEDED(create) ? threadStart(&g_thread) : create;
    g_started = R_SUCCEEDED(start);
    hen::logWrite("diag: heartbeat every %u s, reads %s (thread 0x%08x)",
                  heartbeat_seconds, reads ? "on" : "off", static_cast<unsigned>(start));
    if (!g_started) g_reads_wanted = false;
}

bool readsWanted() {
    return g_reads_wanted && !__atomic_load_n(&g_notes, __ATOMIC_ACQUIRE);
}

Result prepareReads(Service* ro, Handle fs_process, u64 address) {
    if (!ro || fs_process == INVALID_HANDLE || !address)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    alignas(0x1000) static ReadDiag fresh;
    alignas(0x1000) static u64 magic;
    static ReadDiag seen;
    fresh = {};
    Result rc = ouncehenWriteFsHeap(ro, fs_process, address, &fresh, sizeof(fresh));
    if (R_SUCCEEDED(rc)) {
        magic = LayeredFs::ReadDiagMagic;
        rc = ouncehenWriteFsHeap(ro, fs_process, address + offsetof(ReadDiag, magic),
                                 &magic, sizeof(magic));
    }
    if (R_SUCCEEDED(rc)) {
        seen = {};
        rc = ouncehenReadFsHeap(ro, fs_process, address, &seen, sizeof(seen));
        if (R_SUCCEEDED(rc) && (seen.magic != LayeredFs::ReadDiagMagic || seen.reads))
            rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
    hen::logWrite("diag: the notes of reads at 0x%lx: 0x%08x", address, static_cast<unsigned>(rc));
    if (R_FAILED(rc)) return rc;
    g_ro = ro, g_fs_process = fs_process;
    __atomic_store_n(&g_notes, address, __ATOMIC_RELEASE);
    return 0;
}

} // namespace Diag
