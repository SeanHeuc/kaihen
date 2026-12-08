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

// The caller supplies FS's qualified block allocator and its manager object
// (FsProfile in fs_plan.hpp). HEN qualifies the FS image before filling this
// table.
struct FsBlockMethods {
    void* manager;
    uint32_t (*allocate)(void* manager, void** output, uint64_t bytes);
    uint32_t (*release)(void* manager, void* block, uint64_t bytes);
};

struct alignas(16) FsArenaBlock {
    FsArenaBlock* next;
    uint64_t allocation_size;
    uint64_t used;
};

class FsArena {
public:
    FsArena(const FsBlockMethods& methods, uint64_t byte_limit);

    FsArena(const FsArena&) = delete;
    FsArena& operator=(const FsArena&) = delete;

    void* allocate(size_t bytes);
    uint32_t releaseAll();

    uint64_t committedBytes() const { return committed_bytes_; }
    uint32_t lastResult() const { return last_result_; }

private:
    FsBlockMethods methods_;
    FsArenaBlock* blocks_ = nullptr;
    uint64_t committed_bytes_ = 0;
    uint64_t byte_limit_;
    uint32_t last_result_ = 0;
};

} // namespace LayeredFs
