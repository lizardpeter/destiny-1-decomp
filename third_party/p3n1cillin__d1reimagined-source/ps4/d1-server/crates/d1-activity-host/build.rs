// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

//! Records the git commit for `--version` (see `ps4/d1-server/build-version.rs`).

include!("../../build-version.rs");

fn main() {
    emit_build_commit();
}
