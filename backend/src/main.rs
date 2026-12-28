//! d1-backend: replacement online services for Destiny 1 under d1-native.
//!
//! d1-native resolves Bungie, DemonWare and PSN hostnames to this server (`D1_BACKEND`)
//! and sends libSceHttp requests to it as plain HTTP with the original `Host` header.
//! Each service lives in its own module; the HTTP front routes by `Host` and path.
//! It never talks to the real services.

mod account;
mod account_ids;
mod ah;
mod scoreboard;
mod script;
mod appearance;
#[cfg(test)]
mod audit;
mod bap;
mod bungie;
mod content;
mod gear;
mod drops;
mod grid_init;
mod grid_slots;
mod inventory;
mod invest;
mod loot;
mod invitations;
mod item_stats;
mod npwebapi;
mod objectives;
mod pb;
mod progression;
mod quests;
mod rewards;
mod saved;
mod psn;
mod sensor;
mod signon;
mod squads;
mod tower;
mod trade;
mod wipe;
mod members;

use axum::{extract::Request, http::StatusCode, response::IntoResponse, routing::any, Router};
use clap::Parser;
use std::net::{Ipv4Addr, SocketAddr};
use std::sync::Arc;
use tracing::{info, warn};

#[derive(Parser, Debug, Clone)]
#[command(about = "Replacement online services for Destiny 1 under d1-native")]
struct Args {
    /// Address to listen on (use 0.0.0.0 to serve another machine).
    #[arg(long, env = "D1B_BIND", default_value = "127.0.0.1")]
    bind: String,
    /// HTTP port; must match d1-native's D1_BACKEND_HTTP_PORT.
    #[arg(long, env = "D1B_HTTP_PORT", default_value_t = 8080)]
    http_port: u16,
    /// Address the game should connect to for the services after sign-on (this machine
    /// as the client sees it).
    #[arg(long, env = "D1B_PUBLIC_IP", default_value = "127.0.0.1")]
    public_ip: Ipv4Addr,
    /// TCP port of the post-sign-on service.
    #[arg(long, env = "D1B_BAP_PORT", default_value_t = 7400)]
    bap_port: u16,
    /// Package list (one .pkg name per line). Optional: by default every .pkg in
    /// --packages-dir is used. The content manifest registers these packages.
    #[arg(long, env = "D1B_PACKAGES")]
    packages: Option<std::path::PathBuf>,
    /// Directory with the package files, normally `<game dir>/packages` (only read).
    #[arg(long, env = "D1B_PACKAGES_DIR")]
    packages_dir: Option<std::path::PathBuf>,
    /// Where the account (characters) is saved. Without it nothing is kept between runs.
    #[arg(long, env = "D1B_DATA_DIR", global = true)]
    data_dir: Option<std::path::PathBuf>,
    /// A Bungie.net account folder (as `import-bungie` takes; or a folder holding one) to start
    /// the first player with when --data-dir holds no characters for them yet.
    #[arg(long, env = "D1B_STARTER_ACCOUNT")]
    starter_account: Option<std::path::PathBuf>,
    /// The name (PSN online id) the player of this PC goes by: the first account is theirs, whatever name it had.
    #[arg(long, env = "D1B_OWNER")]
    owner: Option<String>,
    #[command(subcommand)]
    command: Option<Command>,
}

/// The membership folder in `dir`: `dir` itself when it holds summary.json, else its only
/// subfolder that does.
fn membership_folder(dir: &std::path::Path) -> Option<std::path::PathBuf> {
    if dir.join("summary.json").is_file() {
        return Some(dir.to_path_buf());
    }
    let mut found = std::fs::read_dir(dir).ok()?.flatten().map(|e| e.path()).filter(|p| p.join("summary.json").is_file());
    let first = found.next()?;
    found.next().is_none().then_some(first)
}

/// Account commands: they change the stored account in --data-dir and exit. Run them while the
/// server is stopped (a running server keeps its own copy and writes it back).
#[derive(clap::Subcommand, Debug, Clone)]
enum Command {
    /// Replace a player's account with one from Bungie.net's Destiny 1 API: a membership folder of
    /// saved responses (summary.json, character-<id>/inventory.json and progression.json).
    ImportBungie {
        dir: std::path::PathBuf,
        /// PSN online id of the player to give it to (default: the first player).
        #[arg(long, default_value = "")]
        player: String,
    },
    /// Add a new character without the creation screens (headless tests): the first of every
    /// appearance option of its race and gender. Race, gender and class are the client's values
    /// (race 0 Human, 1 Awoken, 2 Exo; gender 0 male, 1 female; class 0 Titan, 1 Hunter, 2 Warlock).
    NewCharacter {
        #[arg(long)]
        race: i64,
        #[arg(long)]
        gender: i64,
        #[arg(long)]
        class: i64,
        #[arg(long, default_value = "")]
        player: String,
    },
    /// Dress a character in an item without the game's screens (headless tests): a new instance with every step active
    /// that can be; `--node` picks another node of an exclusive set (a subclass's grenade, jump, ...).
    Dress {
        /// the character's place in the account, from 0
        #[arg(long, default_value_t = 0)]
        character: usize,
        #[arg(long)]
        item: u32,
        #[arg(long)]
        node: Vec<usize>,
        #[arg(long, default_value = "")]
        player: String,
    },
}

fn run(command: Command) -> Result<(), String> {
    match command {
        Command::ImportBungie { dir, player } => {
            let (a, notes) = bungie::import(&dir)?;
            let counts: Vec<_> = a.characters.iter().map(|c| (c.id, c.items.len(), c.records.len())).collect();
            account::replace(&player, a)?;
            for (id, items, records) in counts {
                println!("character {id}: {items} items, {records} records");
            }
            for n in notes {
                println!("note: {n}");
            }
        }
        Command::NewCharacter { race, gender, class, player } => {
            let (rh, gh, ch) = appearance::hashes_of(race, gender, class).ok_or("no such race, gender or class")?;
            let look = appearance::first_look(race, gender).ok_or("no appearance options")?;
            let request = appearance::creation_request(rh, gh, ch, &look)?;
            let mut w = invest::BitWriter::default();
            invest::encode(&mut w, invest::TYPE_CREATE_REQUEST, &request);
            let creation: String = w.finish().iter().map(|x| format!("{x:02x}")).collect();
            let id = account::edit(&player, |a, offset| {
                let id = invest::add_character(a, offset, creation);
                a.client_state.get_or_insert_with(invest::seen_everything_state);
                Ok(id)
            })?;
            println!("character {id}");
        }
        Command::Dress { character, item, node, player } => {
            let (id, (abilities, own)) = account::edit(&player, |a, offset| {
                let id = invest::dress(a, offset, character, item, &node)?;
                Ok((id, gear::abilities(&a.characters[character].items)))
            })?;
            println!("abilities {abilities:x?}, the character's own {own:x?}");
            println!("item {id}");
        }
    }
    Ok(())
}

/// State shared by all handlers.
pub struct Config {
    pub public_ip: Ipv4Addr,
    pub bap_port: u16,
    /// Content build the client reports (`networking:sku_manager: base content version`).
    pub content_version: String,
    /// Content manifest URL handed out in the client config (must be a routed hostname).
    pub manifest_url: String,
    /// The patchable packages, read once in the background after the listeners are up: reading 1,392 package
    /// headers from a cold disk takes minutes, and the client gives up on a server that is not listening
    /// after 30 s. Only the content manifest needs them; it waits for the read.
    pub packages: tokio::sync::OnceCell<Vec<content::Package>>,
    pub package_source: content::PackageSource,
}
pub type Shared = Arc<Config>;

#[tokio::main]
async fn main() {
    tracing_subscriber::fmt()
        .with_env_filter(tracing_subscriber::EnvFilter::try_from_default_env().unwrap_or_else(|_| "info".into()))
        .init();
    let args = Args::parse();
    if let Err(e) = account::init(args.data_dir.clone()) {
        eprintln!("cannot open account store {:?}: {e}", args.data_dir);
        std::process::exit(1);
    }
    if let Some(command) = args.command.clone() {
        if args.data_dir.is_none() {
            eprintln!("--data-dir is needed: the account is stored there");
            std::process::exit(2);
        }
        if let Err(e) = run(command) {
            eprintln!("{e}");
            std::process::exit(1);
        }
        return;
    }
    if let Some(Err(e)) = args.owner.as_deref().map(account::set_owner) {
        warn!("account: the first player keeps their name: {e}");
    }
    if let Some(dir) = &args.starter_account {
        if account::read(|a| a.characters.is_empty()) {
            match membership_folder(dir).ok_or(format!("{}: no summary.json", dir.display())).and_then(|d| bungie::import(&d)) {
                Ok((a, notes)) => {
                    let count = a.characters.len();
                    if let Err(e) = account::replace("", a) {
                        eprintln!("cannot save starter account: {e}");
                        std::process::exit(1);
                    }
                    info!("account: started from {} ({count} characters)", dir.display());
                    for n in notes {
                        info!("account: import note: {n}");
                    }
                }
                Err(e) => warn!("account: starter account not used: {e}"),
            }
        }
    }
    if args.data_dir.is_some() {
        tokio::spawn(account::retry_saves());
    }
    npwebapi::init(args.data_dir.clone());

    let st: Shared = Arc::new(Config {
        public_ip: args.public_ip,
        bap_port: args.bap_port,
        content_version: "56578-1-3407992".into(),
        manifest_url: "http://cdn.signon.deadorbit.net/content/manifest".into(),
        packages: tokio::sync::OnceCell::new(),
        package_source: content::PackageSource { list: args.packages.clone(), dir: args.packages_dir.clone() },
    });
    let bap = tokio::net::TcpListener::bind(format!("{}:{}", args.bind, args.bap_port)).await.expect("bind bap");
    info!("d1-backend BAP on {}:{} tcp+udp", args.bind, args.bap_port);
    tokio::spawn(bap::serve(bap));
    let bap_udp = tokio::net::UdpSocket::bind(format!("{}:{}", args.bind, args.bap_port)).await.expect("bind bap udp");
    tokio::spawn(bap::serve_udp(bap_udp));
    // Activity host: the client reaches it with a second BAP connection ("FAH"), at the
    // address the get-activity-host-proxy reply names.
    let ah = tokio::net::TcpListener::bind(format!("{}:{}", args.bind, bap::AH_PORT)).await.expect("bind activity host");
    info!("d1-backend activity host on {}:{}", args.bind, bap::AH_PORT);
    tokio::spawn(bap::serve_ah(ah));

    let app = Router::new()
        .route("/2.0/oauth/token", any(psn::oauth_token))
        .route("/SignOn", any(signon::sign_on))
        .route("/content/manifest", any(content::manifest))
        .route("/npwebapi/:group/*path", any(npwebapi::request))
        .fallback(any(unhandled))
        .with_state(st.clone());

    let addr: SocketAddr = format!("{}:{}", args.bind, args.http_port).parse().expect("bind address");
    let listener = tokio::net::TcpListener::bind(addr).await.expect("bind");
    info!("d1-backend HTTP on {addr}");
    let loading = st.clone();
    tokio::spawn(async move {
        let n = content::packages(&loading).await.len();
        info!("{n} patchable packages in the content manifest");
    });
    axum::serve(listener, app).await.expect("serve");
}

/// Logs requests nothing handles yet, so the next protocol step is visible.
async fn unhandled(req: Request) -> impl IntoResponse {
    let host = req.headers().get("host").and_then(|h| h.to_str().ok()).unwrap_or("?").to_string();
    let (parts, body) = req.into_parts();
    let body = axum::body::to_bytes(body, 1 << 20).await.unwrap_or_default();
    warn!(
        "unhandled {} http://{}{} headers={:?} body={:?}",
        parts.method,
        host,
        parts.uri,
        parts.headers,
        String::from_utf8_lossy(&body[..body.len().min(2048)])
    );
    StatusCode::NOT_IMPLEMENTED
}

#[cfg(test)]
mod tests {
    #[test]
    fn membership_folder_of_a_starter_account() {
        let root = std::env::temp_dir().join(format!("d1-backend-starter-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(root.join("2-1")).unwrap();
        // nothing to import yet
        assert_eq!(super::membership_folder(&root), None);
        std::fs::write(root.join("2-1/summary.json"), "{}").unwrap();
        assert_eq!(super::membership_folder(&root), Some(root.join("2-1")));
        assert_eq!(super::membership_folder(&root.join("2-1")), Some(root.join("2-1")));
        // two memberships: which one is not ours to guess
        std::fs::create_dir_all(root.join("2-2")).unwrap();
        std::fs::write(root.join("2-2/summary.json"), "{}").unwrap();
        assert_eq!(super::membership_folder(&root), None);
        std::fs::remove_dir_all(&root).unwrap();
    }
}
