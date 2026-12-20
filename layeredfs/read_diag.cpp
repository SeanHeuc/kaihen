// SPDX-License-Identifier: GPL-2.0-only
// (nx2 fork, diagnostics) The resident's notes of the reads in flight
// (usb_mailbox.hpp, ReadDiag), for HEN to copy to the card when a game
// stops. They run on FS workers inside a Read of the game's RomFS storage,
// make no IPC, call nothing of FS's and never wait. Off (one load and a
// branch per read) unless HEN has set ResidentRoot::read_diag.
#include <stdint.h>

#include "resident_adapter.hpp"
#include "usb_mailbox.hpp"

namespace {

inline uint64_t ticks() {
    uint64_t value;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(value));
    return value;
}

LayeredFs::ReadDiag* notes() {
    const auto* root =
        reinterpret_cast<const LayeredFs::ResidentRoot*>(layeredfsContext);
    if (!root) return nullptr;
    auto* diag = reinterpret_cast<LayeredFs::ReadDiag*>(
        __atomic_load_n(&root->read_diag, __ATOMIC_ACQUIRE));
    if (!diag || diag->magic != LayeredFs::ReadDiagMagic) return nullptr;
    return diag;
}

// The end of a path, as much as fits.
void copyName(char* to, const char* path) {
    using LayeredFs::ReadDiagNameSize;
    uint64_t length = 0;
    while (path && path[length]) length++;
    uint64_t at = 0;
    for (uint64_t from = length > ReadDiagNameSize - 1
                             ? length - (ReadDiagNameSize - 1) : 0;
         from < length; from++)
        to[at++] = path[from];
    to[at] = 0;
}

} // namespace

extern "C" void* layeredfsDiagBegin(uint64_t kind, uint64_t offset,
                                    uint64_t size, const char* directory,
                                    const char* name) {
    using namespace LayeredFs;
    ReadDiag* diag = notes();
    if (!diag) return nullptr;
    for (unsigned index = 0; index < ReadDiagSlots; index++) {
        ReadDiagSlot* slot = &diag->slots[index];
        uint64_t free_value = 0;
        if (!__atomic_compare_exchange_n(&slot->busy, &free_value, kind, false,
                                         __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            continue;
        slot->offset = offset;
        slot->size = size;
        // (a file of a folder is told by its name in it; the image by its path)
        copyName(slot->name, name ? name : directory);
        __atomic_store_n(&slot->start, ticks(), __ATOMIC_RELEASE);
        return slot;
    }
    __atomic_fetch_add(&diag->unslotted, 1, __ATOMIC_RELAXED);
    return nullptr;
}

extern "C" void layeredfsDiagReopened() {
    LayeredFs::ReadDiag* diag = notes();
    if (diag) __atomic_fetch_add(&diag->reopened, 1, __ATOMIC_RELAXED);
}

extern "C" void layeredfsDiagEnd(void* taken, uint32_t result) {
    using namespace LayeredFs;
    if (!taken) return;
    auto* slot = static_cast<ReadDiagSlot*>(taken);
    // (a slot is only ever given out of the notes, so they are there)
    ReadDiag* diag = notes();
    if (diag) {
        const uint64_t took = ticks() - slot->start;
        // (two workers may both find theirs the longest: one of them stays)
        if (took > diag->worst_ticks) {
            diag->worst_ticks = took;
            diag->worst_kind = slot->busy;
            diag->worst_offset = slot->offset;
            diag->worst_size = slot->size;
        }
        __atomic_fetch_add(&diag->reads, 1, __ATOMIC_RELAXED);
        if (result) {
            __atomic_fetch_add(&diag->failed, 1, __ATOMIC_RELAXED);
            diag->failed_result = result;
            diag->failed_kind = slot->busy;
            diag->failed_offset = slot->offset;
            diag->failed_size = slot->size;
        }
    }
    __atomic_store_n(&slot->busy, 0, __ATOMIC_RELEASE);
}
