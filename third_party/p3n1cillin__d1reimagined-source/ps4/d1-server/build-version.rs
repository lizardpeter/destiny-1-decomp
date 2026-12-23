// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Shared by the build.rs of the four server binaries (d1-responder, d1-activity-host,
// shadnet-server, d1-oracle): `include!("../../build-version.rs")` and call `emit_build_commit()`.
// It sets `BUILD_GIT_COMMIT` for `env!` in the crate, so `--version` can say which commit the binary
// came from: `D1_BUILD_COMMIT` if set (the VPS builds from a detached checkout), else
// `git rev-parse --short HEAD` plus `-dirty` when tracked files differ, else `unknown`. It never
// fails the build: no git, no checkout or an error all give `unknown`.

fn emit_build_commit() {
    use std::process::Command;
    println!("cargo:rerun-if-env-changed=D1_BUILD_COMMIT");
    for p in ["build.rs", "Cargo.toml", "src"] {
        println!("cargo:rerun-if-changed={p}");
    }
    let git = |args: &[&str]| -> Option<String> {
        let out = Command::new("git").args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).trim().to_string())
    };
    if let Some(head) = git(&["rev-parse", "--git-path", "HEAD"]) {
        println!("cargo:rerun-if-changed={head}");
    }
    let from_env = std::env::var("D1_BUILD_COMMIT").ok().map(|v| v.trim().to_string()).filter(|v| !v.is_empty());
    let commit = from_env.unwrap_or_else(|| match git(&["rev-parse", "--short", "HEAD"]).filter(|c| !c.is_empty()) {
        Some(c) => {
            let dirty = git(&["status", "--porcelain", "--untracked-files=no"]).is_some_and(|s| !s.is_empty());
            if dirty {
                format!("{c}-dirty")
            } else {
                c
            }
        }
        None => "unknown".to_string(),
    });
    println!("cargo:rustc-env=BUILD_GIT_COMMIT={commit}");
}
