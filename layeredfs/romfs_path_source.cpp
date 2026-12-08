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

// The resident's reader for loose RomFS files that a view names by path.
// It runs on FS workers inside a Read of the game's RomFS storage, and uses
// only the FS-internal calls that ExeFS overrides already make there.
#include <stdint.h>

#include "codefs_identity.hpp"
#include "resident_adapter.hpp"

extern "C" {
extern void* layeredfsSdFilesystem __attribute__((visibility("hidden")));
// FS's file Read and Release, from HEN's profile of the FS image.
extern uintptr_t layeredfsFsFileRead __attribute__((visibility("hidden")));
extern uintptr_t layeredfsFsFileRelease __attribute__((visibility("hidden")));
extern uintptr_t layeredfsCodeFsOpenFileOriginal
    __attribute__((visibility("hidden")));
}

namespace {

constexpr uint32_t OpenModeRead = 1;
constexpr uint32_t InvalidSource = 0xd401;

/// Appends text at position, keeping room for the terminating zero.
bool appendPath(char (&path)[LayeredFs::PathSourceCapacity], size_t* position,
                const char* text) {
    for (; *text; text++) {
        if (*position == sizeof(path) - 1) return false;
        path[(*position)++] = *text;
    }
    path[*position] = '\0';
    return true;
}

} // namespace

extern "C" uint32_t layeredfsReadPathSource(void* source, uint64_t offset,
                                            void* destination, uint64_t size) {
    using namespace LayeredFs;
    const auto* path_source = static_cast<const PathSource*>(source);
    if (!path_source || !path_source->directory || (!destination && size) ||
        offset > path_source->size || size > path_source->size - offset ||
        !layeredfsSdFilesystem || !layeredfsFsFileRead ||
        !layeredfsCodeFsOpenFileOriginal)
        return InvalidSource;

    char path[PathSourceCapacity];
    size_t path_length = 0;
    if (!appendPath(path, &path_length, path_source->directory) ||
        (path_source->name &&
         !appendPath(path, &path_length, path_source->name)))
        return InvalidSource;

    const auto open = reinterpret_cast<decltype(CodeFsFileMethods::open)>(
        layeredfsCodeFsOpenFileOriginal);
    const auto release =
        reinterpret_cast<decltype(CodeFsFileMethods::release)>(
            layeredfsFsFileRelease);

    void* file = nullptr;
    CodeFsFileOutput output = {&file};
    uint32_t result = open(layeredfsSdFilesystem, &output, path,
                           OpenModeRead);
    if (result) return result;
    if (!file) return InvalidSource;

    FileSource opened = {
        file,
        reinterpret_cast<FileReadFunction>(layeredfsFsFileRead),
        path_source->base_offset, path_source->size,
    };
    result = readFileSource(&opened, offset, destination, size);
    release(file);
    return result;
}
