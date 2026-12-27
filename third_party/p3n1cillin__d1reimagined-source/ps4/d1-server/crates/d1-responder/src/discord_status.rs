// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

//! Orbit in `D1_DISCORD_STATUS_FILE` at sign-on (which is when the client goes on to orbit), with the
//! servers on the player's own PC. Unset or empty: off. The activity host writes the same file when it
//! serves an activity, and orbit again when the client leaves (the responder has no hook for that: its
//! 104 reply is a poll). Wording and writer: `d1_status`.

use std::sync::{Arc, Mutex, OnceLock};

use d1_status::{Badge, Writer};

/// The client signed on and is heading to orbit. A no-op unless `D1_DISCORD_STATUS_FILE` is set.
pub fn announce_orbit() {
    static W: OnceLock<Option<Arc<Mutex<Writer>>>> = OnceLock::new();
    if let Some(w) = W.get_or_init(Writer::from_env) {
        d1_status::set_shared(w, d1_status::orbit().badged(Badge::Host));
    }
}
