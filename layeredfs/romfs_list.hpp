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

#include <cstddef>
#include <cstdint>

extern "C" {
#include "romfs_path.h"
}

namespace LayeredFs {

/// Receives one file of a RomFS image: its absolute path ("/Model/a.bin"),
/// the offset of its data in the image, and its size. Returning false stops
/// the listing.
using RomfsFileVisitor = bool (*)(void* context, const char* path,
                                  std::uint64_t data_offset,
                                  std::uint64_t size);

enum class RomfsListStatus {
    Success,
    /// The image's metadata is malformed: an entry outside its table, a
    /// name with a separator, file data outside the image, or more entries
    /// than the tables can hold (a loop).
    InvalidRomfs,
    /// Reading the image failed; reader_result has the reader's error.
    ReadFailed,
    /// A path is longer than an FS path, or the tree is deeper than
    /// RomfsListMaximumDepth.
    PathTooLong,
    VisitorStopped,
};

struct RomfsListResult {
    RomfsListStatus status;
    int reader_result;
    std::size_t file_count;
};

constexpr std::size_t RomfsListMaximumDepth = 64;

/// Lists every file of the RomFS image that reader reads, walking its
/// directory tree from the root: a directory's files, then its child
/// directories in turn.
RomfsListResult listRomfsFiles(const RomfsReader& reader,
                               RomfsFileVisitor visitor, void* context);

} // namespace LayeredFs
