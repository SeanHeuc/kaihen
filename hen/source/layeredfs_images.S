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

// The temporary tail bootstrap and the FS-owned mapped resident are built
// separately, then embedded in HEN's image for its one-time installation.
.section .rodata.layeredfs_tail_image, "a"
.balign 16
.global layeredfs_tail_image_start
layeredfs_tail_image_start:
    .incbin "../layeredfs/build/builtin-tail.bin"
.global layeredfs_tail_image_end
layeredfs_tail_image_end:

.section .rodata.layeredfs_builtin_image, "a"
.balign 16
.global layeredfs_builtin_image_start
layeredfs_builtin_image_start:
    .incbin "../layeredfs/build/builtin-resident.bin"
.global layeredfs_builtin_image_end
layeredfs_builtin_image_end:
