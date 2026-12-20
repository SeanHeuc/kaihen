// SPDX-License-Identifier: GPL-2.0-only
// (nx2 fork, experimental) A RomFS image on a USB drive.
//
// The resident runs inside FS and may make no IPC, so it cannot read a USB
// drive itself. A view range whose path starts with UsbImagePathPrefix
// reads the image through this mailbox instead: the resident, on an FS
// worker, writes a request into the mailbox page in FS's heap and sleeps
// until HEN has answered it. HEN polls the page through RO, reads the bytes
// from the drive (its own usb:hs session) and writes them into the window
// after the page through RO, then the result, then completes the request.
// Nothing on that path calls FS, so a worker that waits here cannot keep
// FS from serving HEN.
//
// One request at a time: a worker takes the lock, others sleep until it is
// free. A request HEN does not answer in UsbRequestTimeoutNs fails that
// read, and the mailbox is then dead (every later read fails at once),
// because HEN might still write into the window.
#pragma once

#include <cstdint>

namespace LayeredFs {

/// The path that a view's ranges name the USB image by.
inline constexpr char UsbImagePathPrefix[] = "usb:";

/// The mailbox's page, then its data window, at the end of the region HEN
/// adds to FS's heap (layeredfs_heap_layout.hpp).
inline constexpr std::uint64_t UsbMailboxSize = 0x1000;
inline constexpr std::uint64_t UsbWindowSize = 0x40000;
inline constexpr std::uint64_t UsbReserveSize = UsbMailboxSize + UsbWindowSize;

inline constexpr std::uint64_t UsbRequestTimeoutNs = 15000000000ull;
inline constexpr std::uint64_t UsbLockTimeoutNs = 60000000000ull;
inline constexpr std::uint64_t UsbPollSleepNs = 20000;

/// "NX2USBM1" in memory, written by HEN when it sets the mailbox up.
inline constexpr std::uint64_t UsbMailboxMagic = 0x314d425355325846ull;

struct UsbMailbox {
    /// UsbMailboxMagic once HEN has set the mailbox up; reads fail before.
    std::uint64_t magic;
    /// Zero when free; one while a worker owns the request below.
    std::uint64_t lock;
    /// The sequence of the last request (the resident counts it up).
    std::uint64_t request;
    /// The sequence of the last request HEN answered (HEN publishes it).
    std::uint64_t done;
    /// The request: size bytes of the image at offset, into the window.
    std::uint64_t offset;
    std::uint64_t size;
    /// Zero (the resident sets it with its request), or the result of a
    /// read that failed, which HEN writes before done.
    std::uint64_t result;
    /// Non-zero once a request timed out: every later read fails at once.
    std::uint64_t dead;
    /// Counters for status (resident only increments them).
    std::uint64_t reads;
    std::uint64_t bytes;
    std::uint64_t timeouts;
};

/// (nx2 fork, diagnostics) What the resident is reading right now, for HEN
/// to copy to the card (kaihen.ini, [diag] reads). It sits in the mailbox's
/// page, after the mailbox, and is used only once HEN has mapped the page,
/// written ReadDiagMagic and set ResidentRoot::read_diag to its address.
inline constexpr std::uint64_t ReadDiagOffset = 0x800;
/// "NX2DIAG1" in memory.
inline constexpr std::uint64_t ReadDiagMagic = 0x3147414944325846ull;
inline constexpr unsigned ReadDiagSlots = 8;
inline constexpr unsigned ReadDiagNameSize = 48;
/// The kinds of read a slot holds (ReadDiagSlot::busy).
inline constexpr std::uint64_t ReadDiagGame = 1;  // a read of the game's RomFS
inline constexpr std::uint64_t ReadDiagFile = 2;  // a file of the card, for one

struct ReadDiagSlot {
    /// Zero when free, else the kind of the read in it.
    std::uint64_t busy;
    /// The counter (cntpct_el0) when the read began.
    std::uint64_t start;
    std::uint64_t offset;
    std::uint64_t size;
    /// For a file: the end of its path, zero-terminated.
    char name[ReadDiagNameSize];
};

struct ReadDiag {
    std::uint64_t magic;
    /// Reads finished, and reads that found no free slot.
    std::uint64_t reads;
    std::uint64_t unslotted;
    /// The longest finished read.
    std::uint64_t worst_ticks;
    std::uint64_t worst_kind;
    std::uint64_t worst_offset;
    std::uint64_t worst_size;
    ReadDiagSlot slots[ReadDiagSlots];
    /// Reads that failed, and the last of them. A file's failed read is
    /// counted again as the game's read that it was part of.
    std::uint64_t failed;
    std::uint64_t failed_result;
    std::uint64_t failed_kind;
    std::uint64_t failed_offset;
    std::uint64_t failed_size;
    /// Times the image's kept file failed and was opened again
    /// (romfs_path_source.cpp).
    std::uint64_t reopened;
};
static_assert(ReadDiagOffset + sizeof(ReadDiag) <= UsbMailboxSize);
static_assert(sizeof(UsbMailbox) <= ReadDiagOffset);

} // namespace LayeredFs
