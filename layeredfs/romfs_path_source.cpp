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
// (nx2 fork) romfs_usb_source.cpp
uint32_t layeredfsReadUsbSource(uint64_t image_offset, void* destination,
                                uint64_t size);
// (nx2 fork, diagnostics) read_diag.cpp
void* layeredfsDiagBegin(uint64_t kind, uint64_t offset, uint64_t size,
                         const char* directory, const char* name);
void layeredfsDiagEnd(void* slot, uint32_t result);
void layeredfsDiagReopened();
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

// (nx2 fork) The image's file, kept open between reads. Opening and
// releasing it for every read cost about 4 ms a read on the console, which
// starved a game's video (250 reads of 8 KiB a second, and no more).
//
// The files are in ResidentRoot. image_path is the address of the image's
// path (FS's addresses fit 48 bits) under a generation in its top 16 bits;
// a kept file carries the generation it was kept in the same way. A worker
// takes a file out for the length of its read, so no file is ever used by
// two workers, and puts it back afterwards. The retire hook starts a new
// generation with no image and releases the files: that is when a game's
// storage goes, which is before any view is rebuilt. A file of an older
// generation that a worker put back too late is released by whoever takes
// it out next, never read, so a read never gets another image's file.

constexpr uint64_t AddressMask = (1ull << 48) - 1;

LayeredFs::ResidentRoot* imageRoot() {
    return const_cast<LayeredFs::ResidentRoot*>(
        reinterpret_cast<const LayeredFs::ResidentRoot*>(layeredfsContext));
}

void releaseFile(void* file) {
    reinterpret_cast<decltype(LayeredFs::CodeFsFileMethods::release)>(
        layeredfsFsFileRelease)(file);
}

/// The word that says the kept files are this image's, or zero when they
/// are another's.
uint64_t claimImage(LayeredFs::ResidentRoot* root, uint64_t key) {
    uint64_t owner = __atomic_load_n(&root->image_path, __ATOMIC_ACQUIRE);
    if (!(owner & AddressMask) &&
        __atomic_compare_exchange_n(&root->image_path, &owner, owner | key,
                                    false, __ATOMIC_ACQ_REL,
                                    __ATOMIC_ACQUIRE))
        return owner | key;
    return (owner & AddressMask) == key ? owner : 0;
}

/// An open file of the image that owner names, or null.
void* takeImageFile(LayeredFs::ResidentRoot* root, uint64_t owner) {
    for (uint64_t& slot : root->image_files) {
        const uint64_t kept =
            __atomic_exchange_n(&slot, 0ull, __ATOMIC_ACQ_REL);
        if (!kept) continue;
        void* const file = reinterpret_cast<void*>(kept & AddressMask);
        if (!((kept ^ owner) & ~AddressMask)) return file;
        releaseFile(file);
    }
    return nullptr;
}

/// Puts the file back for the next read. False: the caller releases it.
bool keepImageFile(LayeredFs::ResidentRoot* root, uint64_t owner, void* file) {
    const uint64_t value =
        reinterpret_cast<uint64_t>(file) | (owner & ~AddressMask);
    if (__atomic_load_n(&root->image_path, __ATOMIC_ACQUIRE) != owner)
        return false;
    for (uint64_t& slot : root->image_files) {
        uint64_t empty = 0;
        if (!__atomic_compare_exchange_n(&slot, &empty, value, false,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            continue;
        if (__atomic_load_n(&root->image_path, __ATOMIC_ACQUIRE) == owner)
            return true;
        // A new generation began while this put it back: take it out
        // again, unless another worker already has, and then it is theirs
        // to release.
        uint64_t mine = value;
        return !__atomic_compare_exchange_n(&slot, &mine, 0ull, false,
                                            __ATOMIC_ACQ_REL,
                                            __ATOMIC_ACQUIRE);
    }
    return false;
}

} // namespace

// The retire hook's (resident_adapter.cpp): a game's storage is gone, so
// the image is closed. A storage still open opens it again at its next read.
extern "C" void layeredfsCloseImageFiles() {
    LayeredFs::ResidentRoot* const root = imageRoot();
    if (!root || !layeredfsFsFileRelease) return;
    uint64_t owner = __atomic_load_n(&root->image_path, __ATOMIC_ACQUIRE);
    while (!__atomic_compare_exchange_n(
        &root->image_path, &owner, (owner & ~AddressMask) + AddressMask + 1,
        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
    for (uint64_t& slot : root->image_files) {
        const uint64_t kept =
            __atomic_exchange_n(&slot, 0ull, __ATOMIC_ACQ_REL);
        if (kept) releaseFile(reinterpret_cast<void*>(kept & AddressMask));
    }
}

extern "C" uint32_t layeredfsReadPathSource(void* source, uint64_t offset,
                                            void* destination, uint64_t size) {
    using namespace LayeredFs;
    const auto* path_source = static_cast<const PathSource*>(source);
    // (nx2 fork) the image on a USB drive, through HEN (usb_mailbox.hpp)
    if (path_source && path_source->directory &&
        path_source->directory[0] == 'u' && path_source->directory[1] == 's' &&
        path_source->directory[2] == 'b' && path_source->directory[3] == ':') {
        if ((!destination && size) || offset > path_source->size ||
            size > path_source->size - offset)
            return InvalidSource;
        return layeredfsReadUsbSource(path_source->base_offset + offset,
                                      destination, size);
    }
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
    // (nx2 fork) only the image (a whole path, no name) is kept open: the
    // loose files of a folder are many and each is read little.
    ResidentRoot* const root =
        path_source->name || !layeredfsFsFileRelease ? nullptr : imageRoot();
    const uint64_t owner = root ? claimImage(
        root, reinterpret_cast<uint64_t>(path_source->directory)) : 0;

    // (nx2 fork, diagnostics) null unless HEN turned the notes on
    void* const diag = layeredfsDiagBegin(2, path_source->base_offset + offset,
                                          size, path_source->directory,
                                          path_source->name);
    void* file = owner ? takeImageFile(root, owner) : nullptr;
    uint32_t result = 0;
    // A kept file that fails (the card came back from sleep, say) is
    // released and the read done once more with a file just opened.
    for (bool kept = file != nullptr;; kept = false) {
        if (!file) {
            CodeFsFileOutput output = {&file};
            result = open(layeredfsSdFilesystem, &output, path, OpenModeRead);
            if (result || !file) {
                if (!result) result = InvalidSource;
                layeredfsDiagEnd(diag, result);
                return result;
            }
        }
        FileSource opened = {
            file,
            reinterpret_cast<FileReadFunction>(layeredfsFsFileRead),
            path_source->base_offset, path_source->size,
        };
        result = readFileSource(&opened, offset, destination, size);
        if (!result || !kept) break;
        releaseFile(file);
        file = nullptr;
        layeredfsDiagReopened();
    }
    if (result || !owner || !keepImageFile(root, owner, file))
        releaseFile(file);
    layeredfsDiagEnd(diag, result);
    return result;
}
