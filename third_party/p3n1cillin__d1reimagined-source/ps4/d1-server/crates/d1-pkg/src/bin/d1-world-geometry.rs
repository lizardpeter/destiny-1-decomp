// SPDX-License-Identifier: GPL-2.0-or-later
//! The level geometry of a world as one GLB, from the user's own packages. `d1-sandbox-geometry.py` is the
//! usual way to run this: it turns a world's name into the bubbles to read.
//!
//! The output is game data: it is refused inside a source checkout.

use std::path::PathBuf;

use anyhow::Context;
use clap::Parser;
use d1_pkg::content::Content;
use d1_pkg::{glb, world};

#[derive(Parser)]
struct Args {
    /// Packages folder; repeat for a split dump (base, then update).
    #[arg(long, required = true)]
    packages: Vec<PathBuf>,
    /// The Node program.
    #[arg(long, default_value = "node")]
    node: PathBuf,
    /// tools/script-host/tools/unpack.mjs, which decodes the packages' blocks.
    #[arg(long)]
    unpacker: PathBuf,
    /// The GLB to write.
    #[arg(long)]
    out: PathBuf,
    /// `<static world hash>:<bubble index>:<slice set>`, repeatable.
    #[arg(long = "bubble", required = true)]
    bubbles: Vec<String>,
    /// The sandbox's map of the world: what lies farthest from its walk map is left out first.
    #[arg(long)]
    near: Option<PathBuf>,
    /// Largest file, in bytes.
    #[arg(long, default_value_t = 60_000_000)]
    limit: usize,
}

fn main() -> anyhow::Result<()> {
    let args = Args::parse();
    let folder = args
        .out
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(".".as_ref());
    std::fs::create_dir_all(folder)?;
    anyhow::ensure!(
        !folder
            .canonicalize()?
            .ancestors()
            .any(|a| a.join(".git").exists()),
        "refusing to write inside a source checkout: the geometry is game data"
    );
    let mut content = Content::open(&args.packages, &args.node, &args.unpacker)?;
    let manifests = content.of_class(world::MANIFEST);
    let mut placed = world::Placed::default();
    let mut worlds = std::collections::BTreeMap::new();
    for spec in &args.bubbles {
        let mut f = spec.split(':');
        let mut next = || f.next().with_context(|| format!("bad --bubble {spec}"));
        let hash = u32::from_str_radix(next()?.trim_start_matches("0x"), 16)?;
        let (bubble, set): (usize, u32) = (next()?.parse()?, next()?.parse()?);
        let bubbles = worlds
            .entry(hash)
            .or_insert_with(|| world::bubbles(&mut content, &manifests, hash))
            .as_ref()
            .with_context(|| format!("no world with hash {hash:#010x} in these packages"))?;
        if let Some(&tag) = bubbles.get(bubble) {
            world::placed(&mut content, tag, set, &mut placed);
        }
    }
    let near = args
        .near
        .as_deref()
        .map(walk_points)
        .transpose()?
        .unwrap_or_default();
    let (mut scene, stats) = world::build(&mut content, &placed);
    let (bytes, done) = glb::write_within(&mut scene, args.limit, &near)?;
    std::fs::write(&args.out, &bytes)?;
    println!(
        "{}",
        serde_json::json!({"out": args.out, "bytes": bytes.len(), "reduced": done, "stats": stats})
    );
    Ok(())
}

/// The walk map's vertices: `mesh[].verts` of the sandbox's map file, three numbers each.
fn walk_points(path: &std::path::Path) -> anyhow::Result<Vec<[f32; 3]>> {
    let map: serde_json::Value = serde_json::from_slice(&std::fs::read(path)?)
        .with_context(|| format!("{}", path.display()))?;
    let numbers = |v: &serde_json::Value| {
        v.as_array()
            .into_iter()
            .flatten()
            .filter_map(|n| n.as_f64())
            .collect::<Vec<_>>()
    };
    Ok(map["mesh"]
        .as_array()
        .into_iter()
        .flatten()
        .flat_map(|m| {
            numbers(&m["verts"])
                .chunks_exact(3)
                .map(|p| [p[0] as f32, p[1] as f32, p[2] as f32])
                .collect::<Vec<_>>()
        })
        .collect())
}
