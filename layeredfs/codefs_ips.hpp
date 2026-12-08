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

#include "codefs_nso.hpp"

namespace LayeredFs {

enum class NsoIpsStatus {
    Success,
    InvalidInput,
    InvalidName,
    InvalidPatch,
    OutOfMemory,
    TooManyRecords,
};

struct NsoIpsList {
    NsoPatchRecord* first;
    NsoPatchRecord* last;
    size_t count;
};

using NsoIpsAllocate = void* (*)(void* context, size_t size);

// A patch name is a hexadecimal prefix of the 32-byte NSO build ID followed
// by .ips or .ips32. As in Atmosphere, omitted build-ID bytes must be zero.
bool nsoIpsNameMatchesBuildId(const char* path, const uint8_t build_id[32]);

// The input bytes must remain live until every reader of the list retires.
// A failed parse may leave records in the arena; discard that arena on failure.
NsoIpsStatus appendNsoIpsRecords(NsoIpsList* list,
                                 const uint8_t* bytes, size_t size,
                                 NsoIpsAllocate allocate, void* context,
                                 size_t record_limit);

} // namespace LayeredFs
