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

#include <stddef.h>
#include <stdint.h>

namespace LayeredFs {

struct CodeFsFileOutput {
    void** value;
};

struct CodeFsFileBuffer {
    void* data;
    uint64_t capacity;
};

struct CodeFsFileMethods {
    // Direct FS-owned methods of the qualified image: OpenFile, Read,
    // GetSize and Release.
    uint32_t (*open)(void* filesystem, CodeFsFileOutput* out,
                     const char* path, uint32_t mode);
    uint32_t (*read)(void* file, uint64_t* out_count, int64_t offset,
                     const CodeFsFileBuffer* buffer, int64_t size,
                     uint32_t option);
    uint32_t (*get_size)(void* file, int64_t* out_size);
    void (*release)(void* file);
};

enum class CodeFsIdentityStatus {
    Success,
    NotChecked,
    InvalidInput,
    OpenFailed,
    SizeFailed,
    ReadFailed,
    InvalidPolicy,
    UnsupportedProgram,
    RequestedProgramMismatch,
};

struct CodeFsIdentityResult {
    CodeFsIdentityStatus status;
    uint32_t fs_result;
    uint64_t program_id;
    /// The policy's META flags mark a 64-bit process.
    bool is_64bit;
};

/// Read the signed policy's ACI0 program ID from this CodeFS object.
/// The returned ID is only an identity candidate. Callers must separately
/// qualify the native CodeFS object and exclude kaiHEN's package donor.
CodeFsIdentityResult readCodeFsIdentity(void* filesystem,
                                        const CodeFsFileMethods& methods);

} // namespace LayeredFs
