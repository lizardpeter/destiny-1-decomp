// SPDX-License-Identifier: GPL-2.0-or-later
//! Decompressed entry payloads of the PS4 packages, by tag.
//!
//! Compressed blocks are decoded by a child process, `node tools/script-host/tools/unpack.mjs --blocks` (Blam
//! Network's MIT poodle), so no Oodle library is needed. `d1-oracle` reads the same bytes with the client's own decoder.

use std::collections::{HashMap, VecDeque};
use std::io::{Read, Write};
use std::path::Path;
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};

use anyhow::Context;

use crate::{tag_index, tag_pkg, Entry, Estate, BLOCK_PLAIN_SIZE};

/// The decoding process: a u32 length and the stored block go in, a u32 length and the plain bytes come back. It
/// ends when its input closes, which dropping this does.
struct Decoder {
    _child: Child,
    input: ChildStdin,
    output: ChildStdout,
}

impl Decoder {
    fn start(node: &Path, script: &Path) -> anyhow::Result<Self> {
        let mut child = Command::new(node)
            .arg(script)
            .arg("--blocks")
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .spawn()
            .with_context(|| format!("cannot start {}", node.display()))?;
        let input = child.stdin.take().context("no input pipe")?;
        let output = child.stdout.take().context("no output pipe")?;
        Ok(Self {
            _child: child,
            input,
            output,
        })
    }

    fn decode(&mut self, stored: &[u8]) -> anyhow::Result<Vec<u8>> {
        self.input
            .write_all(&u32::try_from(stored.len())?.to_le_bytes())?;
        self.input.write_all(stored)?;
        self.input.flush()?;
        let mut size = [0; 4];
        self.output.read_exact(&mut size)?;
        let size = u32::from_le_bytes(size) as usize;
        anyhow::ensure!(
            (1..=BLOCK_PLAIN_SIZE).contains(&size),
            "a block did not decode"
        );
        let mut plain = vec![0; size];
        self.output.read_exact(&mut plain)?;
        // A block may be shorter than the ceiling; the rest reads as zeros.
        plain.resize(BLOCK_PLAIN_SIZE, 0);
        Ok(plain)
    }
}

pub struct Content {
    estate: Estate,
    decoder: Decoder,
    cache: HashMap<(usize, u32), Vec<u8>>,
    order: VecDeque<(usize, u32)>,
    newest: HashMap<u16, usize>,
}

const CACHE_BLOCKS: usize = 512;

impl Content {
    pub fn open(
        packages: &[std::path::PathBuf],
        node: &Path,
        unpacker: &Path,
    ) -> anyhow::Result<Self> {
        let (estate, _) = Estate::load_dirs_lenient(packages)?;
        // Locale 0 packages, the newest generation of each id.
        let mut newest: HashMap<u16, usize> = HashMap::new();
        for (i, p) in estate.packages.iter().enumerate() {
            if p.locale() == 0 {
                let slot = newest.entry(p.id()).or_insert(i);
                if estate.packages[*slot].gen() < p.gen() {
                    *slot = i;
                }
            }
        }
        anyhow::ensure!(!newest.is_empty(), "no packages found");
        Ok(Self {
            estate,
            decoder: Decoder::start(node, unpacker)?,
            cache: HashMap::new(),
            order: VecDeque::new(),
            newest,
        })
    }

    fn entry(&self, tag: u32) -> Option<(usize, Entry)> {
        let id = u16::try_from(tag_pkg(tag)).ok()?;
        let package = *self.newest.get(&id)?;
        let entry = self.estate.packages[package].entry(tag_index(tag))?;
        // not `has_data()`: that is false under 16 bytes, and a vertex buffer header has 12.
        (entry.size() > 0).then_some((package, entry))
    }

    /// The class word of an entry. For a resource header this is the tag of its data.
    pub fn class(&self, tag: u32) -> Option<u32> {
        self.entry(tag).map(|(_, e)| e.class_tag)
    }

    /// Every tag whose entry has this class.
    pub fn of_class(&self, class: u32) -> Vec<u32> {
        let mut out: Vec<u32> = self
            .newest
            .values()
            .flat_map(|&i| {
                let p = &self.estate.packages[i];
                let id = p.id();
                p.entries()
                    .filter(move |e| e.class_tag == class && e.has_data())
                    .map(move |e| crate::make_tag(id, e.index))
            })
            .collect();
        out.sort_unstable();
        out
    }

    fn block(&mut self, package: usize, index: u32) -> anyhow::Result<&[u8]> {
        let key = (package, index);
        if !self.cache.contains_key(&key) {
            let p = &self.estate.packages[package];
            let block = p
                .block(index)
                .ok_or_else(|| anyhow::anyhow!("{}: no block {index}", p.name))?;
            let stored = self.estate.read_block_stored(p, &block)?;
            let plain = if block.compressed() {
                self.decoder.decode(&stored)?
            } else {
                stored
            };
            if self.order.len() >= CACHE_BLOCKS {
                if let Some(old) = self.order.pop_front() {
                    self.cache.remove(&old);
                }
            }
            self.order.push_back(key);
            self.cache.insert(key, plain);
        }
        Ok(&self.cache[&key])
    }

    /// The payload of one entry, concatenated forward across blocks when it spans them.
    pub fn read(&mut self, tag: u32) -> Option<Vec<u8>> {
        let (package, entry) = self.entry(tag)?;
        let size = usize::try_from(entry.size()).ok()?;
        let mut data = Vec::with_capacity(size);
        let (mut block, mut offset) = (entry.block(), entry.block_off() as usize);
        while data.len() < size {
            let plain = self.block(package, block).ok()?;
            let end = plain.len().min(offset + (size - data.len()));
            if offset >= end {
                return None;
            }
            data.extend_from_slice(&plain[offset..end]);
            block += 1;
            offset = 0;
        }
        Some(data)
    }
}
