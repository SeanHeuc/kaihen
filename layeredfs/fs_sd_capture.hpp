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

namespace LayeredFs {

using FsSdMemoryRead = bool (*)(void* context, std::uint64_t address,
                                void* output, std::size_t size);

/// The SD filesystem object's two vtables as addresses in FS: the text base
/// plus FsProfile::sd_vtable and sd_interface_vtable (fs_plan.hpp).
struct FsSdVtables {
    std::uint64_t vtable;
    std::uint64_t interface_vtable;
};

struct CapturedFsSdFilesystem {
    std::uint64_t object;
    std::uint64_t interface;
    std::uint32_t clone_references;
};

// Inspect the domain ID of a converted clone of an open command-18 SD child.
// The original child session remains open while the clone is closed.
bool captureFsSdFilesystem(FsSdMemoryRead read, void* context,
                           std::uint64_t domain_table,
                           std::uint32_t object_id,
                           const FsSdVtables& vtables,
                           CapturedFsSdFilesystem* output,
                           std::uint32_t* failure_step = nullptr);

// After closing the converted clone, prove exactly one reference disappeared
// and the original SD child still owns the same FS object.
bool confirmFsSdFilesystemLease(FsSdMemoryRead read, void* context,
                                const CapturedFsSdFilesystem& sd,
                                const FsSdVtables& vtables);

} // namespace LayeredFs
