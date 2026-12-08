/*
 * Copyright (c) ouncebrew
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// RO's private ro:dmnt endpoint (../../common/ro_dmnt.h): reads and writes
// of the FS process's code memory for kaiHEN, and RO's diagnostics.
#pragma once

#include <switch/types.h>

struct RoFsPatchSession {};

/// Answers one request on an ro:dmnt session. The reply is left in @p message.
void roFsMemoryDispatch(void* message, RoFsPatchSession* owner);
Result roFsMemoryClose(RoFsPatchSession* owner);
