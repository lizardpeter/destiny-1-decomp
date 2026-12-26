//! BAP 23/24. The request (0055b220) gives the first list. The response
//! (0055b620, 0055b9a0) repeats it, then supplies the second list in the same order.
//! Looking for a name anywhere in the packet loses repeats and matches prefixes.

use crate::invest::{account_id_for_slot, account_slot};

const PLATFORM: u8 = 7;
const MEMBERSHIP: u8 = 0xff;
/// 002b8550 writes 0x120 bits. 002b8480 reads them and computes the rest of the
/// 0x30-byte PlayerIdentity locally. Its first 20 bytes hold the zero-terminated name.
const PLATFORM_BYTES: usize = 0x120 / 8;
/// 00568800 and 00569370 give 0055b620 this much room for the header and both decoded lists.
const MAX_COUNT: usize = (0x1ff6a - 0x20) / (0x30 + 8);

/// An unknown player has no local id. Leave a zero entry at that position so
/// the following names still line up. Looking somebody up never assigns a slot.
pub fn translate(request: &[u8], players: &[String]) -> Option<Vec<u8>> {
    let &[hi, lo, from, to, ref values @ ..] = request else { return None };
    let count = u16::from_be_bytes([hi, lo]) as usize;
    let size = match (from, to) {
        (PLATFORM, MEMBERSHIP) => PLATFORM_BYTES,
        (MEMBERSHIP, PLATFORM) => 8,
        _ => return None,
    };
    if count > MAX_COUNT || values.len() != count * size {
        return None;
    }
    let mut out = Vec::with_capacity(4 + count * (PLATFORM_BYTES + 8));
    out.extend_from_slice(request);
    if from == PLATFORM {
        for row in values.as_chunks::<PLATFORM_BYTES>().0 {
            let end = row[..20].iter().position(|&b| b == 0)?;
            let id = players.iter().position(|name| name.as_bytes() == &row[..end]).map_or(0, account_id_for_slot);
            out.extend_from_slice(&id.to_be_bytes());
        }
    } else {
        for row in values.as_chunks::<8>().0 {
            let id = i64::from_be_bytes(*row);
            let mut record = [0; PLATFORM_BYTES];
            if let Some(name) = account_slot(id).and_then(|slot| players.get(slot)) {
                // As in 002b8580: the native name is at most 16 bytes and the rest is zero.
                record[..name.len()].copy_from_slice(name.as_bytes());
            }
            out.extend_from_slice(&record);
        }
    }
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::invest::ACCOUNT_ID_BASE;

    fn platform(name: &str) -> [u8; 36] {
        let mut row = [0; 36];
        row[..name.len()].copy_from_slice(name.as_bytes());
        row
    }

    #[test]
    fn one_record_per_name_including_repeats_and_unknowns() {
        let players = ["Ann".into(), "Anna".into(), "SixteenLetters01".into()];
        let mut request = vec![0, 5, 7, 255];
        for name in ["Anna", "Annette", "SixteenLetters01", "Anna", "Ann"] {
            let mut row = platform(name);
            row[20..23].copy_from_slice(b"Ann"); // not part of the name
            request.extend_from_slice(&row);
        }
        let reply = translate(&request, &players).unwrap();
        let (echo, ids) = reply.split_at(request.len());
        assert_eq!(echo, request);
        let a = ACCOUNT_ID_BASE;
        let b = a + (1 << 32);
        let c = a + (2 << 32);
        assert_eq!(ids, [b, 0, c, b, a].map(i64::to_be_bytes).concat());

        let mut reverse = vec![0, 5, 255, 7];
        reverse.extend_from_slice(ids);
        let reply = translate(&reverse, &players).unwrap();
        let (echo, names) = reply.split_at(reverse.len());
        assert_eq!(echo, reverse);
        assert_eq!(names, ["Anna", "", "SixteenLetters01", "Anna", "Ann"].map(platform).concat());
    }

    #[test]
    fn only_registered_account_roots_have_names() {
        let mut request = vec![0, 3, 255, 7];
        for id in [ACCOUNT_ID_BASE + 7, ACCOUNT_ID_BASE + (1 << 32), i64::MIN] {
            request.extend_from_slice(&id.to_be_bytes());
        }
        let reply = translate(&request, &["Ann".into()]).unwrap();
        assert_eq!(reply[request.len()..], [0; 3 * 36]);
    }

    #[test]
    fn counts_and_sizes_must_fit_both_lists() {
        assert_eq!(translate(&[0, 0, 7, 255], &[]), Some(vec![0, 0, 7, 255]));
        for bad in [&[][..], &[0, 1, 7], &[0, 0, 1, 7], &[0, 1, 7, 255], &[0, 0, 255, 7, 0]] {
            assert!(translate(bad, &[]).is_none());
        }
        let mut request = vec![0, 0, 255, 7];
        for count in [2337, 2338] {
            request[..2].copy_from_slice(&(count as u16).to_be_bytes());
            request.resize(4 + 8 * count, 0);
            assert_eq!(translate(&request, &[]).is_some(), count == 2337);
        }
    }
}
