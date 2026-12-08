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

#include "layeredfs_view_prep.hpp"

namespace {

constexpr Result InvalidInput =
    MAKERESULT(Module_Libnx, LibnxError_BadInput);

} // namespace

Result planLayeredFsRomfs(FsStorage* base, LayeredFsPreparedRomfs* output) {
    if (!base || !serviceIsActive(&base->s) || !output) return InvalidInput;

    *output = {};
    s64 size = 0;
    Result result = fsStorageGetSize(base, &size);
    if (R_FAILED(result)) return result;
    if (size < static_cast<s64>(sizeof(output->signature)))
        return InvalidInput;
    result = fsStorageRead(base, 0, output->signature,
                           sizeof(output->signature));
    if (R_FAILED(result)) return result;
    output->original_size = static_cast<u64>(size);
    return 0;
}
