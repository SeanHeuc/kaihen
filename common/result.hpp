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
extern "C" {
#include <switch/result.h>
}

// Result helpers in the style of libstratosphere's results_common.hpp, for
// code whose failure handling is to abort the operation and return. Where a
// failure path must also release or roll back, keep an explicit
// `if (R_FAILED(rc))` instead.

// Returns from the enclosing function when a step fails, carrying its Result.
#define R_TRY(expr)                                                            \
    do {                                                                       \
        const Result _r_try_rc = (expr);                                       \
        if (R_FAILED(_r_try_rc)) return _r_try_rc;                             \
    } while (0)

// Returns res from the enclosing function unless the condition holds. Use one
// per precondition so each reads as its own guard clause.
#define R_UNLESS(expr, res)                                                    \
    do {                                                                       \
        if (!(expr)) return (res);                                             \
    } while (0)

// Returns success from the enclosing function.
#define R_SUCCEED() return 0
