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

#pragma once

#include <switch.h>

/// What identifies the game's RomFS storage to the FS resident: a view binds
/// to a storage of this size whose first bytes are this signature.
struct LayeredFsPreparedRomfs {
    u8 signature[32];
    u64 original_size;
};

/// Reads the storage's size and signature from HEN, never from an FS hook.
Result planLayeredFsRomfs(FsStorage* base, LayeredFsPreparedRomfs* output);
