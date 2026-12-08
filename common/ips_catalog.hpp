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

#include <switch.h>

namespace Kaihen {

// Scans the named patch directory's patchsets and applies files named for the
// module's 32-byte build ID. A missing directory is an ordinary no-patch case.
// The caller owns sd and the image buffer.
Result applyIpsCatalog(FsFileSystem* sd, const char* directory,
                       const u8 build_id[32], u8* image,
                       size_t image_size, size_t protected_size,
                       size_t image_offset);

} // namespace Kaihen
