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

#include "codefs_scan.hpp"

namespace LayeredFs {

/// Projects an immutable flat CodeFS view into FS's 0x310-byte directory
/// records. `cursor` belongs to one native directory wrapper.
uint32_t readCodeFsDirectoryView(const CodeFsViewEntry* entries,
                                 size_t entry_count, uint32_t* cursor,
                                 uint32_t mode, uint64_t* read_count,
                                 const CodeFsDirectoryBuffer* buffer);

uint32_t countCodeFsDirectoryView(size_t entry_count, uint32_t mode,
                                  uint64_t* count);

} // namespace LayeredFs
