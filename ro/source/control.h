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

#include <switch/types.h>
#include <switch/result.h>

// Private connection owned by the RO process, independent of an ldr:ro client.
// The first caller provides it. After that only the HEN at its other end may
// replace it, when a new HEN takes over.
Result roControlAdopt(Handle copied_session, u64 caller_pid, u64* out_hen_pid);
Result roControlCreateHomebrewSession(Handle process, Handle* out_client);
