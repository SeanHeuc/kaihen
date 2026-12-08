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

#include "romfs_mount_bindings.hpp"
#include "sd_file_catalog.hpp"

namespace LayeredFs {

enum class RomfsMountPlanStatus {
    Ready,
    InvalidInput,
    InvalidProgram,
    NoLooseFiles,
    OpenFailed,
    OriginalSizeFailed,
    UnsupportedChange,
    InvalidRomfs,
    OutOfMemory,
    CleanupFailed,
    BindFailed,
};

struct RomfsMountPlanResult {
    RomfsMountPlanStatus status;
    uint32_t fs_result;
    SdFileCatalogStatus catalog_status;
};

struct RomfsMountPlan;

// This composer accepts existing files, including replacements with a
// different size. New paths require rebuilt directory and hash tables, and
// leave the native storage selected until that metadata composer is ready.
RomfsMountPlanResult buildRomfsMountPlan(
    RomfsMountPlan** output, void* storage, uint64_t program_id,
    void* sd_filesystem, OriginalReadFunction original_read,
    OriginalSizeFunction original_size,
    const CodeFsDirectoryMethods& directory_methods,
    const CodeFsFileMethods& file_methods,
    const FsBlockMethods& block_methods,
    uint64_t metadata_byte_limit, size_t file_limit);

const MountedView* romfsMountView(const RomfsMountPlan* plan);
RomfsMountOwner* romfsMountOwner(RomfsMountPlan* plan);

// For a prepared plan that was never bound. The return value is false when a
// release failed; keep the plan pointer and retry later in that case.
bool releaseRomfsMountPlan(RomfsMountPlan* plan);

} // namespace LayeredFs
