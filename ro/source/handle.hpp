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

namespace ounce {

/// Owns one kernel handle. Operations that can fail remain explicit elsewhere.
class HandleOwner {
  public:
    HandleOwner() = default;
    HandleOwner(const HandleOwner&) = delete;
    HandleOwner& operator=(const HandleOwner&) = delete;

    ~HandleOwner() {
        reset();
    }

    Handle get() const {
        return handle_;
    }

    void reset(Handle handle = INVALID_HANDLE) {
        if (handle_ != INVALID_HANDLE) {
            svcCloseHandle(handle_);
        }
        handle_ = handle;
    }

  private:
    Handle handle_ = INVALID_HANDLE;
};

} // namespace ounce
