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

#include "codefs_identity.hpp"
#include "codefs_view.hpp"

namespace LayeredFs {

/// One member of an ExeFS package (a PFS0 such as exefs.nsp): its name and
/// where its bytes lie in the package file.
struct CodeFsPackageFile {
    char name[CodeFsNameCapacity];
    uint64_t offset;
    uint64_t size;
};

enum class CodeFsPackageStatus {
    Success,
    /// The package file could not be opened: the title has none.
    Absent,
    /// The file is not a well-formed PFS0, or a member lies outside it.
    Invalid,
    ReadFailed,
    /// The package has more members than the caller's capacity.
    CapacityExceeded,
};

/// Reads the member list of the PFS0 at path. Only the header, the entries
/// and the names are read; members are read later through their offsets.
CodeFsPackageStatus readCodeFsPackage(void* filesystem, const char* path,
                                      const CodeFsFileMethods& methods,
                                      CodeFsPackageFile* files,
                                      size_t capacity, size_t* count);

} // namespace LayeredFs
