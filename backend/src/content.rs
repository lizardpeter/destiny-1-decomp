//! Content manifest ("CdnContentManifest", fetched from the URL in the sign-on client
//! config during `bootflow:content_check`, processed by eboot+0x2B0980).
//!
//! Retail manifests start with a 0x108-byte signature block checked against Bungie's
//! keys when the byte at 0x18DC974 is set; d1-native clears it when D1_BACKEND is used,
//! so ours is unsigned. Schema (0x1911470):
//! ```text
//!  1 repeated {1 int, 2 string[129], 3 int, 4 string[129]}            (x64)
//!  2 repeated {1 int, 2 int, 3 {...}, 4 int, 5 bool, 6 string[48]}     (x64, offers)
//!  3 repeated {1 int id, 2 string[257] package name, 3 int package id,
//!              4 int64}                                                (x1500)
//!  4 repeated {1 string[257], 2 int}                                    (x800)
//!  5 string[37]  GUID; must match client config id 101
//! ```
//! Field 3 is the patchable package list that `bootflow:package_registration`
//! (0x79E740) registers with the resource system (0x78AF50 -> 0xCDBD0 -> 0xD6300).
//! Entries whose id has top nibble 0xB are entitlement-gated; others are always
//! registered. Registration checks the package header against the entry: header u16 at
//! 0x04 must equal field 3 (else -91) and header u64 at 0x08 must equal field 4 (else
//! -90), so the backend reads both from the package files' headers.

use crate::{pb, Shared};
use axum::extract::State;
use std::collections::BTreeMap;
use tracing::info;

pub const MANIFEST_GUID: &str = "d1b00000-0000-4000-8000-000000000001";

/// One patchable package file. Every generation of a package is listed: a newer
/// generation's block table points into older generation files (block `patch_id`), e.g.
/// ps4_client_bootstrap_patchabl_0172_5 keeps its first entry in ..._0172_0.pkg, and the
/// loader only opens files the manifest registered (English only for localized packages).
pub struct Package {
    pub file: String,
    pub id: u16,
    /// Header u64 at 0x08 (checked against manifest field 4).
    pub key: u64,
}

/// Parses a `packages.txt` listing (one `.pkg` file name per line) and reads each chosen
/// package's header from `dir` (only the first 0x140 bytes are needed).
pub fn load_packages(list: &str, dir: &std::path::Path) -> Vec<Package> {
    // (package id, generation) -> file name
    let mut files: BTreeMap<(u16, u32), String> = BTreeMap::new();
    for line in list.lines().map(str::trim).filter(|l| l.ends_with(".pkg")) {
        let stem = &line[..line.len() - 4];
        let Some((base, generation)) = stem.rsplit_once('_') else { continue };
        let Ok(generation) = generation.parse::<u32>() else { continue };
        let mut parts: Vec<&str> = base.split('_').collect();
        // localized: ..._<id>_<locale>_<gen>
        let locale = parts.last().copied().filter(|p| p.len() <= 3 && p.chars().all(|c| c.is_ascii_lowercase()));
        if let Some(l) = locale {
            if l != "en" {
                continue;
            }
            parts.pop();
        }
        let Some(id) = parts.last().and_then(|p| u16::from_str_radix(p, 16).ok().filter(|_| p.len() == 4)) else {
            continue; // unpatchable bootstrap packages have no id and ship on disc
        };
        files.insert((id, generation), line.to_string());
    }
    files
        .into_iter()
        .filter_map(|((id, _), file)| {
            use std::io::Read;
            let mut h = [0u8; 0x10];
            let mut f = std::fs::File::open(dir.join(&file)).map_err(|e| tracing::warn!("{file}: {e}")).ok()?;
            f.read_exact(&mut h).ok()?;
            let hid = u16::from_le_bytes([h[4], h[5]]);
            if hid != id {
                tracing::warn!("{file}: header package id {hid:#x} != name id {id:#x}");
            }
            Some(Package { file, id: hid, key: u64::from_le_bytes(h[8..16].try_into().unwrap()) })
        })
        .collect()
}

/// Where the patchable packages come from: a list of file names (or the folder's own listing) in a folder.
#[derive(Clone, Default)]
pub struct PackageSource {
    pub list: Option<std::path::PathBuf>,
    pub dir: Option<std::path::PathBuf>,
}

fn read_packages(src: &PackageSource) -> Vec<Package> {
    let Some(dir) = &src.dir else { return Vec::new() };
    let list = match &src.list {
        Some(list) => std::fs::read_to_string(list).expect("read packages list"),
        None => std::fs::read_dir(dir)
            .expect("read packages dir")
            .filter_map(|e| e.ok()?.file_name().into_string().ok())
            .collect::<Vec<String>>()
            .join("\n"),
    };
    load_packages(&list, dir)
}

/// The packages, read once (on a blocking thread); callers before the read is done wait for it.
pub async fn packages(st: &crate::Config) -> &Vec<Package> {
    st.packages
        .get_or_init(|| async {
            let src = st.package_source.clone();
            tokio::task::spawn_blocking(move || read_packages(&src)).await.expect("read packages")
        })
        .await
}

pub async fn manifest(State(st): State<Shared>) -> Vec<u8> {
    let mut m = pb::Msg::new();
    let packages = packages(&st).await;
    for (i, p) in packages.iter().enumerate().take(1500) {
        let entry = pb::Msg::new()
            .uint(1, (i + 1) as u64)
            .str(2, &p.file)
            .uint(3, u64::from(p.id))
            .uint(4, p.key);
        m = m.msg(3, entry);
    }
    if packages.len() > 1500 {
        tracing::warn!("content: {} package files, the client takes 1500", packages.len());
    }
    info!("content: manifest requested ({} package files)", packages.len());
    m.str(5, MANIFEST_GUID).into_bytes()
}
