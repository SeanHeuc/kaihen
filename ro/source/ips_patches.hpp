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

#include <switch/types.h>

// Opens the SD filesystem on an already initialized root borrowed for this
// call. RO owns the returned filesystem object and never calls HEN to read it.
Result roAdoptPatchFilesystem(Handle root);
void roClosePatchFilesystem();

// Apply matching IPS/IPS32 files to a validated, writable mapped NRO.
Result roApplyNroPatches(const u8 build_id[32], u8* image, size_t size);
