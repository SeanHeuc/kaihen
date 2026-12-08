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

#include "layeredfs_heap_channel.hpp"

namespace {
constexpr Result InvalidState = MAKERESULT(Module_Libnx, LibnxError_BadInput);
}

LayeredFsHeapChannel::LayeredFsHeapChannel(Handle storage,
                                         s64 pointer_offset, s64 data_offset)
    : pointer_offset_(pointer_offset), data_offset_(data_offset) {
    serviceCreate(&storage_.s, storage);
    storage_.s.own_handle = false;
}

LayeredFsHeapChannel::~LayeredFsHeapChannel() {
    if (active_) restore();
}

Result LayeredFsHeapChannel::begin() {
    if (active_ || !serviceIsActive(&storage_.s)) return InvalidState;
    const Result result = fsStorageRead(&storage_, pointer_offset_,
                                        &original_pointer_, sizeof(original_pointer_));
    if (R_SUCCEEDED(result)) active_ = true;
    return result;
}

Result LayeredFsHeapChannel::read(u64 address, void* output, size_t size) {
    if (!active_ || (!output && size)) return InvalidState;
    if (!size) return 0;
    Result result = fsStorageWrite(&storage_, pointer_offset_,
                                   &address, sizeof(address));
    if (R_SUCCEEDED(result) && size)
        result = fsStorageRead(&storage_, data_offset_, output, size);
    return result;
}

Result LayeredFsHeapChannel::write(u64 address, const void* bytes,
                                  size_t size) {
    if (!active_ || (!bytes && size)) return InvalidState;
    if (!size) return 0;
    Result result = fsStorageWrite(&storage_, pointer_offset_,
                                   &address, sizeof(address));
    if (R_SUCCEEDED(result) && size)
        result = fsStorageWrite(&storage_, data_offset_, bytes, size);
    return result;
}

Result LayeredFsHeapChannel::restore() {
    if (!active_) return InvalidState;
    const Result result = fsStorageWrite(&storage_, pointer_offset_,
                                         &original_pointer_,
                                         sizeof(original_pointer_));
    if (R_SUCCEEDED(result)) active_ = false;
    return result;
}
