//! Bungie sign-on service: `POST https://www*.signon.{deadorbit,gravityshavings}.net/SignOn`
//! (`c_signon_service_client`). Request and response are protobuf.
//!
//! Response schema (eboot table 0x1910CC0; handler 0x2AA420, success path 0x2AADA0):
//! ```text
//!  1  int     response type: 0 success, 1 queued, 2 denied, 3 user action required
//!  2  msg     success (schema 0x1910DF0):
//!       1,2,3 bytes[16]  (2 and 3 are kept as session keys)
//!       4     bytes[<=512] security token
//!       5     int64  token expiry (absolute, seconds) — or 11: relative seconds
//!       6     uint32 IPv4 of the next server: the address bytes as a little-endian u32
//!             (127.0.0.1 = 0x0100007F)
//!       7     uint32 port of the next server
//!       9     msg {1,2,3 float}
//!  3  msg     queue (002ab100)
//!  4  msg     client_config (0x15B67E0): 1 cookie int64, 2 social_matchmaking_id int32,
//!             3 bytes: engine configuration stream (decoded by callback 0x2AAD90 ->
//!             0x1DB190 -> 0x1033F80): u32 magic 0x123456, then {u32 id, value}... ending
//!             with id 0. Id 100 = content manifest URL, 101 = its expected GUID, 102 =
//!             URL suffix (strings: varint length + bytes).
//!  5  int64   silo id
//!  6  string  content build version
//!  7  msg     denial (002ab340): 1 reason, 4 message, ...
//!  8  int     flags (bits copied to sign-on state)
//! 10  msg     {1 repeated int32}
//! 12  int64   server clock (seconds) — client logs its clock offset
//! 13  string  server environment
//! 14  int32   external IPv4 for STUN
//! ```

use crate::{pb, Shared};
use axum::{body::Bytes, extract::State, http::HeaderMap};
use std::time::{SystemTime, UNIX_EPOCH};
use tracing::info;

/// Session keys handed to the client in success fields 2 and 3 (kept at +0x2539 / +0x2549 of
/// the BAP connection). BAP uses them to protect the secure hello response: AES-128-CBC with
/// the first, HMAC-SHA256 with the second (0xB34F70).
pub const SESSION_AES_KEY: [u8; 16] = [0x22; 16];
pub const SESSION_HMAC_KEY: [u8; 16] = [0x33; 16];

pub async fn sign_on(State(st): State<Shared>, headers: HeaderMap, body: Bytes) -> Vec<u8> {
    let host = headers.get("host").and_then(|h| h.to_str().ok()).unwrap_or("?");
    info!("signon: request via {host}, {} bytes\n{}", body.len(), pb::dump(&body, 2));
    let Some(name) = player(&body).filter(|name| crate::psn::register(name).is_ok()) else {
        // 002aa420 case 2 checks that the denial message is present. Reason 0
        // takes 002ab340's generic denial path. Keep filesystem details in the log.
        return pb::Msg::new().uint(1, 2).msg(7, pb::Msg::new().uint(1, 0)).into_bytes();
    };
    let now = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    // The client stores field 6 as the address's bytes in memory order (127.0.0.1 must be
    // sent as 0x0100007F; 0x7F000001 shows up as 1.0.0.127 in its BAP status).
    let ip = u32::from_le_bytes(st.public_ip.octets());
    let success = pb::Msg::new()
        .bytes(1, &[0x11; 16])
        .bytes(2, &SESSION_AES_KEY)
        .bytes(3, &SESSION_HMAC_KEY)
        .bytes(4, format!("d1-backend:{name}").as_bytes())
        .int(5, (now + 86400) as i64)
        .uint(6, u64::from(ip))
        .uint(7, u64::from(st.bap_port));
    let resp = pb::Msg::new()
        .uint(1, 0)
        .msg(2, success)
        .msg(4, pb::Msg::new().int(1, 1).int(2, 0).bytes(3, &client_config(&st)))
        .uint(5, 1)
        .str(6, &st.content_version)
        .int(12, now as i64)
        .str(13, "d1-backend");
    let out = resp.into_bytes();
    info!("signon: success -> next server {}:{} ({} bytes)", st.public_ip, st.bap_port, out.len());
    out
}

/// Field 2 holds the JSON written by native_sign_on_token. A malformed name must
/// never silently select the first player. PLACEHOLDER is itself a valid online id.
fn player(body: &[u8]) -> Option<String> {
    let token = pb::first_bytes(body, 2)?;
    let json: serde_json::Value = serde_json::from_slice(&token).ok()?;
    Some(json["access_token"].as_str()?.strip_prefix("d1b-D1NATIVE-")?.to_owned())
}

/// Engine configuration ("client config") stream carried in sign-on field 4.3.
fn client_config(st: &Shared) -> Vec<u8> {
    let mut b = Vec::new();
    b.extend_from_slice(&0x123456u32.to_le_bytes());
    let mut string = |id: u32, s: &str| {
        b.extend_from_slice(&id.to_le_bytes());
        let mut n = s.len() as u64;
        loop {
            let c = (n & 0x7f) as u8;
            n >>= 7;
            b.push(if n == 0 { c } else { c | 0x80 });
            if n == 0 {
                break;
            }
        }
        b.extend_from_slice(s.as_bytes());
    };
    string(100, &st.manifest_url);
    string(101, crate::content::MANIFEST_GUID);
    b.extend_from_slice(&0u32.to_le_bytes());
    b
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_a_valid_named_player_gets_a_sign_on_token() {
        let _guard = crate::account::test_store();
        let st = Shared::new(crate::Config {
            public_ip: std::net::Ipv4Addr::LOCALHOST,
            bap_port: 7400,
            content_version: "test".into(),
            manifest_url: "test".into(),
            packages: Default::default(),
            package_source: Default::default(),
        });
        let rt = tokio::runtime::Builder::new_current_thread().build().unwrap();
        let sign = |json: &str| {
            let request = pb::Msg::new().str(2, json).into_bytes();
            rt.block_on(sign_on(State(st.clone()), HeaderMap::new(), request.into()))
        };
        let response = sign(r#"{"access_token": "d1b-D1NATIVE-PLACEHOLDER"}"#);
        let success = pb::first_bytes(&response, 2).unwrap();
        assert_eq!(pb::first_bytes(&success, 4).unwrap(), b"d1-backend:PLACEHOLDER");
        for invalid in ["{}", "{", r#"{"access_token":"d1b-D1NATIVE-"}"#, r#"{"access_token":"d1b-D1NATIVE-placeholder"}"#] {
            // Denial (type 2, field 7, generic reason), without a success object.
            assert_eq!(sign(invalid), [8, 2, 58, 2, 8, 0]);
        }
        assert_eq!(crate::account::players(), ["PLACEHOLDER"]);
    }
}
