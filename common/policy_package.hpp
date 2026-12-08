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

struct SignedPolicy {
    static constexpr size_t Capacity = 0x2000;
    u8 bytes[Capacity] = {};
    u32 size = 0;
};

// Read the signed policy from an installed title through an initialized,
// borrowed fsp-ldr session. The caller keeps the root session open.
Result readSignedPolicy(Handle loader_root, u64 program_id, u8 storage_id,
                        u8 attributes, SignedPolicy* out);

// Read a signed policy saved on SD through an initialized FS root.
Result readSavedPolicy(Handle fs_root, const char* path, SignedPolicy* out);

// Save the policy separately so later HEN boots can rebuild the package from
// the current executable without another stock game launch.
Result saveSignedPolicy(Handle fs_root, const char* path, const SignedPolicy& policy);

// Build a flat ExeFS package with /main from SD and /main.npdm from policy.
Result writeExeFsPackage(Handle fs_root, const char* executable_path,
                         const char* package_path, const SignedPolicy& policy);
