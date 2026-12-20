// SPDX-License-Identifier: GPL-2.0-only
// (nx2 fork, diagnostics) Two aids for a game that stops answering where no
// PC can watch the console (handheld). Both are off unless
// /kaihen/config/kaihen.ini turns them on, and neither needs another build:
//
//   [diag]
//   heartbeat = 5   ; a line in /kaihen/heartbeat.txt every 5 seconds
//   reads = 1       ; with the heartbeat: the reads in flight inside FS
//
// The heartbeat is a thread of HEN's that appends one line to the card each
// time, and says in it how long the write before took. After a stop, the
// file tells when the card stopped taking writes: at once (FS or the card
// stopped) or never (they went on, so it was the game or the picture).
//
// reads makes the LayeredFS resident note each read it is serving (of the
// game's RomFS, and of a file of the card for it) in a page HEN reads
// through RO (../../layeredfs/usb_mailbox.hpp, ReadDiag). The heartbeat
// writes the ones that have lasted over a second, and the longest finished.
// It needs the fork's RO (the page is mapped as the USB mailbox is).
#pragma once

#include <switch.h>

namespace Diag {

/// Starts the heartbeat if seconds is not zero. reads: whether the
/// resident's notes are wanted. Once, when HEN has its FS root.
void configure(Handle fs_root, u32 heartbeat_seconds, bool reads);

/// Whether the resident's notes are wanted and not yet set up.
bool readsWanted();

/// Clears the notes at address (in the mapped mailbox page) and writes
/// their mark there; the heartbeat reads them from then on. The caller
/// then gives the address to the resident.
Result prepareReads(Service* ro, Handle fs_process, u64 address);

} // namespace Diag
