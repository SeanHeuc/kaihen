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

#include "policies.hpp"
#include "../../common/policy_package.hpp"

namespace {
constexpr u64 MigrationProgramId = 0x040000000000003a;
constexpr char MigrationMain[] = "/kaihen/bin/hen/main";
constexpr char MigrationPackage[] = "/kaihen/bin/hen/exefs.nsp";
}

Result prepareMigrationPackage(const BootstrapInput& input, BootstrapOperation* stage) {
    SignedPolicy policy = {};
    *stage = BootstrapOperation_ReadMigrationPolicy;
    Result rc = readSignedPolicy(input.loader_root_session, MigrationProgramId,
                                 NcmStorageId_BuiltInSystem, 1, &policy);
    if (R_FAILED(rc)) return rc;

    *stage = BootstrapOperation_WriteMigrationPackage;
    return writeExeFsPackage(input.fs_root_session, MigrationMain, MigrationPackage, policy);
}
