// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

use super::*;

/// Sessions as the game would have made them: player → fireteam.
#[derive(Default)]
struct Fake {
    parties: Vec<Vec<&'static str>>,
    closed: bool,
    limit: usize,
    invitations: Vec<(String, String, String)>,
    notified: Vec<String>,
}

impl World for Fake {
    fn party(&mut self, npid: &str) -> Option<Party> {
        let i = self.parties.iter().position(|p| p.iter().any(|m| *m == npid))?;
        let members = self.parties[i].iter().map(|m| m.to_string()).collect();
        Some(Party { id: format!("session-{i}"), members, open: !self.closed, record: vec![7; 0x4E] })
    }
    fn limit(&mut self, _: &[String]) -> usize {
        self.limit
    }
    fn invitation(&mut self, session: &str, from: &str, to: &str, _: &[u8]) -> Option<String> {
        self.invitations.push((session.into(), from.into(), to.into()));
        Some(format!("inv-{}", self.invitations.len()))
    }
    fn notify_invite(&mut self, _: &str, _: &str, _: &str, to: &str) {
        self.notified.push(to.into());
    }
}

fn fake() -> Fake {
    Fake { limit: 6, ..Fake::default() }
}

fn temp(name: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!("d1-chat-{name}-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    dir
}

fn config(dir: &Path) -> Config {
    std::fs::write(dir.join("roles.tsv"), "# tester\ttitle\tadmin\nboss\tFounder\t1\nhelper\tGuide\t0\n").unwrap();
    Config { roles: Some(dir.join("roles.tsv")), state: Some(dir.join("state.json")), reports: Some(dir.join("reports")), vouched_only: false, join: false }
}

struct Room {
    chat: Chat,
    world: Fake,
    now: u64,
    who: Vec<Sender>,
    next_conn: u64,
}

impl Room {
    fn new(cfg: Config) -> Room {
        Room { chat: Chat::new(cfg), world: fake(), now: 1_000_000_000_000, who: Vec::new(), next_conn: 1 }
    }

    fn join(&mut self, npid: &str, tester: Option<&str>) {
        self.next_conn += 1;
        self.who.retain(|w| w.npid != npid);
        self.who.push(Sender { npid: npid.into(), tester: tester.map(str::to_owned), conn: self.next_conn, secret: None });
        self.raw(npid, br#"{"mod":"chat","op":"hello","v":1}"#);
    }

    fn raw(&mut self, npid: &str, body: &[u8]) -> Out {
        let who = self.who.iter().find(|w| w.npid == npid).unwrap().clone();
        self.chat.handle(who, body, self.now, &mut self.world)
    }

    /// Send a line or a command, well after the last one.
    fn send(&mut self, npid: &str, text: &str) -> Out {
        self.now += 40_000;
        self.fast(npid, "global", text)
    }

    fn fast(&mut self, npid: &str, ch: &str, text: &str) -> Out {
        let op = if text.starts_with('/') { "cmd" } else { "say" };
        self.raw(npid, json!({ "mod": "chat", "op": op, "ch": ch, "text": text, "n": 9 }).to_string().as_bytes())
    }
}

/// What `npid` was sent, of one kind.
fn got<'a>(out: &'a Out, npid: &str, op: &str) -> Vec<&'a Value> {
    out.to.iter().filter(|(to, v)| to == npid && v["op"] == op).map(|(_, v)| v).collect()
}

fn note(out: &Out, npid: &str) -> String {
    got(out, npid, "note").iter().map(|v| v["text"].as_str().unwrap()).collect::<Vec<_>>().join(" | ")
}

fn trio(name: &str) -> (Room, PathBuf) {
    let dir = temp(name);
    let mut r = Room::new(config(&dir));
    r.join("Alice", Some("boss"));
    r.join("Bob", Some("bob"));
    r.join("Cara", Some("helper"));
    (r, dir)
}

fn starred_text(text: &str) -> Option<String> {
    screen(text).map(|s| s.text)
}

/// Swearing goes out as typed beside the starred text; slurs don't go out, and words that are also insults to a group
/// stay starred in both.
#[test]
fn swearing_is_sent_both_ways() {
    for text in ["fuck this", "what a shit boss", "bullshit", "damn", "you bastard", "kick his ass", "asshole ogre", "son of a bitch", "merde alors", "f u c k"] {
        let s = screen(text).unwrap_or_else(|| panic!("{text} was refused"));
        assert_eq!(s.said, text);
    }
    assert!(screen("fuck this").unwrap().text.starts_with("****"));
    let s = screen("co za Pedał, kurwa").unwrap();
    assert!(s.said.starts_with("co za *****") && s.said.ends_with("kurwa") && !s.text.contains("kurwa"), "{}", s.said);
}

#[test]
fn text_is_cleaned_to_one_visible_line() {
    assert_eq!(clean(" a\u{202E}b\u{200B}c\n\td\u{7}  "), "abc d");
    assert_eq!(clean("e\u{301}"), "é");
    assert_eq!(clean("x\u{301}\u{301}\u{301}\u{301}\u{301}"), "x\u{301}\u{301}");
    assert_eq!(clean("\u{200B}\u{FEFF}"), "");
}

#[test]
fn a_line_cannot_be_padded_to_fake_a_second_one() {
    assert_eq!(clean("hi      \u{3000}\u{2003}\u{3164}\u{AD}\u{E0041}   Admin: \u{202E}free"), "hi Admin: free");
}

#[test]
fn the_state_lists_personal_mutes_and_counts_down_a_server_mute() {
    let (mut r, _) = trio("state-muted");
    let out = r.send("Bob", "/mute Alice");
    assert_eq!(got(&out, "Bob", "state")[0]["muted"], json!(["Alice"]));
    assert_eq!(got(&out, "Bob", "state")[0]["muted_for"], 0);
    r.send("Alice", "/modmute Bob 5 x");
    let out = r.chat.tick(r.now, &mut r.world);
    assert_eq!(got(&out, "Bob", "state")[0]["muted_for"], 300);
    assert!(got(&r.chat.tick(r.now + 5000, &mut r.world), "Bob", "state").is_empty(), "not every tick");
    assert_eq!(got(&r.send("Bob", "/unmute Alice"), "Bob", "state")[0]["muted"], json!([]));
}

#[test]
fn line_ids_keep_rising_across_a_restart() {
    let (mut r, dir) = trio("ids");
    let first = got(&r.send("Alice", "one"), "Bob", "line")[0]["id"].as_u64().unwrap();
    let second = got(&r.send("Alice", "two"), "Bob", "line")[0]["id"].as_u64().unwrap();
    assert!(second > first);
    let mut again = Room::new(config(&dir));
    again.now = r.now + 1000;
    again.join("Alice", Some("boss"));
    let out = again.fast("Alice", "global", "three");
    assert!(got(&out, "Alice", "line")[0]["id"].as_u64().unwrap() > second);
}

#[test]
fn ordinary_game_talk_is_left_alone() {
    for text in [
        "Cocytus", "assassin", "Scunthorpe", "class", "Cryptarch", "Titan", "Thorn", "grenade", "shotgun",
        "kill the boss", "Nightstalker", "Dreadnaught", "Hive ritual", "analyse", "Skolas", "Vex", "Crota's end",
        "Schuss", "matar al jefe", "nicht so schnell", "bitte", "con la escopeta", "el dragón negro",
        "el año que viene", "ele pede ajuda", "press the pedal", "es ist sehr hell",
        "Do you have the Gjallarhorn?", "Atheon is in the Vault of Glass", "gg, that was a close one",
        "I died again", "pass the ball", "got 1280 kills", "raid at 20:30?", "version 1.2.3", "e.g. the hammer",
    ] {
        assert_eq!(starred_text(text).as_deref(), Some(text), "{text}");
        assert_eq!(blocked(text), None, "{text}");
    }
}

#[test]
fn swearing_is_masked_and_slurs_and_threats_are_not_sent() {
    for text in ["fuck this", "you are shit", "sh1t", "what an arschloch", "quelle merde", "puta escopeta", "kurwa"] {
        let shown = starred_text(text).unwrap_or_else(|| panic!("{text} was refused"));
        assert!(shown.contains('*') && shown != text, "{text} -> {shown}");
    }
    for text in [
        "nigger", "n1gger", "you faggot", "kys", "k y s", "just kill yourself", "go die", "i will rape you",
        "killyourself", "k ys", "go die!", "you retard", "geh sterben", "neger", "maricón", "MARICON", "send nudes", "n i g g e r", "suck my dick", "show me your vagina",
        "i will kill you", "pédé", "ty pedał",
    ] {
        assert_eq!(starred_text(text), None, "{text}");
    }
    assert_eq!(starred_text("el dragón, fuck: ¡qué año!").as_deref(), Some("el dragón, ****: ¡qué año!"));
    assert_eq!(starred_text("f u c k this").as_deref(), Some("* * * * this"));
    assert!(starred_text("you bastard").is_some_and(|s| s.contains('*')));
    assert!(!shown("xXfuckXx").contains("fuck"));
    assert_eq!(shown("@everyone <b>"), "@everyone <b>", "plain text to the client: no markup is read");
}

#[test]
fn ordinary_sentences_are_not_taken_for_threats() {
    for text in [
        "lets go die", "let's go die", "we go die here", "wanna go die together", "you kill yourself with that rocket every time",
        "let it go, die Hexe kommt", "let me go die in peace", "you will find it, i will find you a chest", "go and die again later", "the boss will go. die and retry",
        "wait for my super", "nice shot, do that again", "i always die at the jumping puzzle", "who has the relic", "we wiped on the last phase",
        "ich geh sterben, kurz warten", "cuidado, o boss vai te matar", "ele vai se matar caindo ali", "careful, the fall will kill you",
        "don't kill yourself on the jump", "he will kill himself falling there", "the boss will end your life", "if you go die there we wipe",
        "you hang yourself on that ledge", "der Boss bringt dich um", "le boss va te tuer",
        "attention, tu vas te tuer en tombant", "cuidado, el jefe te va a matar", "così ti ammazzi",
        "attento, il boss ti uccide", "nie zabij się na skoku", "boss cię zabije", "pas op, de baas maakt je dood", "das bringt dich nicht weiter", "die Hexe ist gleich tot", "wer hat das Relikt", "warte auf meine Ultimative",
        "je suis en retard", "le boss va mourir", "il va crever bientôt", "tu vas mourir si tu restes là", "attends mon super", "qui a la relique",
        "me mata, te lo juro", "me muero de risa", "you'll kill yourself if you jump", "don't kill yourself with that rocket", "careful you might kill yourself", "el jefe va a morir", "espera mi super", "quién tiene la reliquia", "vamos a matar al jefe",
        "o boss vai morrer", "me mata te juro", "vou morrer aqui", "espera o meu super", "quem tem a relíquia", "bora matar o chefe",
        "li abbiamo ammazzati tutti", "il boss sta per morire", "muoio sempre qui", "aspetta la mia super", "chi ha la reliquia", "che bella partita",
        "naciśnij pedał gazu", "boss zaraz padnie", "zabiję go za chwilę", "czekaj na mój super", "kto ma relikwię", "dobra gra",
        "de baas gaat dood", "wacht op mijn super", "wie heeft het relikwie", "ik ga weer dood", "goed gespeeld",
    ] {
        assert!(starred_text(text).is_some(), "{text}");
    }
}

#[test]
fn an_order_to_the_reader_is_refused_wherever_it_stands() {
    for text in [
        "you kill yourself", "you hang yourself", "tu suicídate", "o mátate", "no kill yourself", "shut up and go die",
        "why dont you kill yourself", "why don't you just go die", "Why don't you go die", "i hope you kill yourself", "can you end your life pls",
        "kill yourself noob", "dude kill yourself", "lol. kill yourself", "lol kill yourself and leave", "hang yourself idiot",
        "@bob go die", "noob just end your life", "bring dich um du opfer", "geh sterben du noob", "häng dich auf du lappen",
        "suicide toi sale noob", "va te pendre connard", "mátate idiota", "suicídate ya", "muérete basura", "vai te matar lixo",
        "seu lixo vai se matar", "ammazzati idiota", "ucciditi coglione", "zabij się debilu", "pleeg zelfmoord sukkel",
        "u r a retard", "such a retard", "total retard",
    ] {
        assert_eq!(starred_text(text), None, "{text}");
    }
}

#[test]
fn retard_and_pedal_pass_as_everyday_words_and_not_as_slurs() {
    for text in ["je suis en retard", "press the pedal", "the brake pedal"] {
        assert_eq!(starred_text(text).as_deref(), Some(text), "{text}");
    }
    for text in ["what a retard", "youre a retard", "you're a retard", "ur a retard", "ty pedał"] {
        assert_eq!(starred_text(text), None, "{text}");
    }
    assert_eq!(starred_text("co za Pedał").as_deref(), Some("co za *****"));
}

#[test]
fn a_player_on_another_set_can_be_muted_reported_and_modmuted() {
    let (mut a, _) = trio("hub-a");
    let dir = temp("hub-b");
    let mut b = Room::new(config(&dir));
    b.join("Dan", Some("dan"));
    let hub = a.send("Alice", "/g hello over there").hub;
    let out = b.chat.hub_line(hub[0].to_string().as_bytes(), b.now);
    assert!(!json!(got(&out, "Dan", "line")).to_string().contains("t:boss"), "the key stays on the server");
    assert!(note(&b.send("Dan", "/report Alice rude"), "Dan").starts_with("Reported"));
    assert!(note(&b.send("Dan", "/mute Alice"), "Dan").contains("muted for you"));
    assert!(got(&b.chat.hub_line(hub[0].to_string().as_bytes(), b.now), "Dan", "line").is_empty());
    let history = b.chat.history_for("t:dan", b.now);
    assert_eq!(history["lines"], json!([]), "history honours the mute");
    assert!(note(&b.send("Dan", "/w Alice hi"), "Dan").contains("isn't on this server set"));
}

#[test]
fn invites_stop_while_muted_and_repeat_once_a_minute() {
    let (mut r, _) = trio("invite-limit");
    r.world.parties = vec![vec!["Alice"], vec!["Bob"]];
    r.send("Bob", "/invite Cara");
    r.fast("Bob", "global", "/invite Cara");
    assert_eq!(r.world.invitations.len(), 1);
    r.send("Alice", "/modmute Bob 5 x");
    assert!(note(&r.send("Bob", "/invite Cara"), "Bob").contains("muted"));
    assert_eq!(r.world.invitations.len(), 1);
}

#[test]
fn one_reporter_cannot_fill_the_report_folder() {
    let dir = temp("report-cap");
    for i in 0..=REPORTS_PER_REPORTER {
        let written = write_report(&dir, &dir.join(format!("report-{i}-aa.json")), "-aa.json", &json!({})).unwrap();
        assert_eq!(written, i < REPORTS_PER_REPORTER);
    }
    assert!(write_report(&dir, &dir.join("report-0-bb.json"), "-bb.json", &json!({})).unwrap());
}

/// Everyday words of each covered language: none is starred or refused because it is bad in another.
const EVERYDAY: &[(&str, &str)] = &[
    ("en", "the and you that this with have from they we one all there their what out about who get which go me when make can like time just him know take people into year your good some could them see other than then now look only come its over think also back after use two how our work first well way even new want because any these give day most us hell bite die kill boss gun pass ball hard long hot wet head hand box nut pot cock pit end bum fun sand bit got hit mist gift rat bin man men van von brief mode pedal rope bone come organ member joint screw blow job nail beaver balls"),
    ("de", "der die das und ist nicht ich du er sie es wir ihr ein eine mit auf für von zu den dem im an bei nach aus wie was wer wo wann warum ja nein bitte danke gut schlecht hallo tschüss heute morgen gestern jetzt dann noch schon sehr viel wenig groß klein alt neu dick dünn hell dunkel schnell langsam spät früh fahrt gift mist rat bad hose fass kurz lang warte komm geh schau boss waffe schuss tor art bald arm kind mann frau glocke nackt latte sack ei eier nuss"),
    ("fr", "le la les un une des et est pas je tu il elle nous vous ils avec pour dans sur par de du au aux que qui quoi quand comment pourquoi oui non merci salut bonjour bonsoir bien mal très trop peu beaucoup grand petit vieux neuf bon mauvais vite tard tôt rat bite con queue chatte poule bourré baiser pine cul pet slip string noir douche figue prune bouton nouille sucer"),
    ("es", "el la los las un una y es no yo tú él ella nosotros ellos con para en por de del al que quién qué cuando cómo sí gracias hola adiós bien mal muy mucho poco grande pequeño viejo nuevo bueno malo año años día noche negro negra blanco rojo pollo polla huevo huevos leche concha coger pico bicho cola mono pata pato pájaro bollo conejo perra zorra culo"),
    ("pt", "o a os as um uma e é não eu tu ele ela nós eles com para em por de do da no na que quem quando como sim obrigado olá tchau bem mal muito pouco grande pequeno velho novo bom mau ano anos dia noite negro negra branco pede pedir peito pau pinto saco veado bicha fila rola bunda cueca puto gozar comer pica broche"),
    ("it", "il lo la i gli le un uno una e è non io tu lui lei noi voi loro con per in su da di del al che chi quando come perché sì no grazie ciao bene male molto poco grande piccolo vecchio nuovo buono cattivo anno giorno notte nero negro bianco figa fico pesce uccello palla palle sega scopa scopare tette pene ano culo topa mona"),
    ("pl", "i w na z do nie tak to jest są ja ty on ona my wy oni się że co kto gdzie kiedy jak dlaczego dziękuję proszę cześć dobrze źle bardzo dużo mało duży mały stary nowy dobry zły rok dzień noc czarny biały fart pizza kot pies laska pała jaja członek rura broń strzał szef czekaj idź"),
    ("nl", "de het een en is niet ik jij hij zij wij met voor in op van naar uit bij aan dat die dit wat wie waar wanneer hoe waarom ja nee dank hallo doei goed slecht heel veel weinig groot klein oud nieuw dik dun licht donker snel langzaam laat vroeg lul kut pik poes zak bal ballen neuken slet hoer vent mens kind"),
];

/// Swearing in its own language that stays starred although it is in the list above.
const STILL_STARRED: &str = "cock balls nackt latte sucer baiser chatte pine cul polla culo leche coger zorra perra puto pica broche gozar bunda \
    figa scopare tette pene sega lul kut neuken slet hoer";

#[test]
fn everyday_words_of_one_language_are_left_alone() {
    let starred: Vec<&str> = STILL_STARRED.split_whitespace().collect();
    let wrong: Vec<String> = EVERYDAY
        .iter()
        .flat_map(|(lang, words)| words.split_whitespace().map(move |w| (lang, w)))
        .filter(|(_, w)| !starred.contains(w) && starred_text(w).as_deref() != Some(*w))
        .map(|(lang, w)| format!("{lang}:{w} -> {:?}", starred_text(w)))
        .collect();
    assert_eq!(wrong, Vec::<String>::new());
}

#[test]
fn links_addresses_numbers_and_keys_are_not_sent() {
    for text in [
        "see https://example.com/x", "www.foo.org", "join discord.gg/abc", "bit.ly/x1", "mail me a@b.de",
        "call +1 (555) 123-4567", "my key d1r_9fQ2xLm48ZpT7vKa3bNc",
    ] {
        assert!(blocked(text).is_some(), "{text}");
    }
}

#[test]
fn two_players_talk_on_the_global_channel_and_history_is_kept() {
    let (mut r, _) = trio("global");
    let out = r.send("Alice", "hello all");
    let line = got(&out, "Bob", "line")[0];
    assert_eq!((&line["ch"], &line["from"], &line["title"], &line["text"]), (&json!("global"), &json!("Alice"), &json!("Founder"), &json!("hello all")));
    assert_eq!(line.get("n"), None);
    assert_eq!(got(&out, "Alice", "line")[0]["n"], 9);
    assert_eq!(out.hub[0]["line"]["text"], "hello all");
    r.join("Dan", Some("dan"));
    let who = r.who.last().unwrap().clone();
    let out = r.chat.handle(who.clone(), br#"{"mod":"chat","op":"hello"}"#, r.now, &mut r.world);
    assert_eq!(got(&out, "Dan", "history")[0]["lines"][0]["text"], "hello all");
    let out = r.chat.handle(who, br#"{"mod":"chat","op":"hello"}"#, r.now + HISTORY_MS + 2000, &mut r.world);
    assert_eq!(got(&out, "Dan", "history")[0]["lines"], json!([]));
}

#[test]
fn the_state_names_admins_only_for_a_vouched_tester() {
    let dir = temp("state");
    let mut r = Room::new(config(&dir));
    r.join("boss", None); // the tester's name, but nobody vouched
    let who = r.who[0].clone();
    let out = r.chat.handle(who, br#"{"mod":"chat","op":"hello"}"#, r.now, &mut r.world);
    let you = &got(&out, "boss", "state")[0]["you"];
    assert_eq!((&you["admin"], &you["title"]), (&json!(false), &Value::Null));
    for cmd in ["/pull x", "/goto x", "/modmute x 5 y", "/modunmute x", "/say hi"] {
        assert_eq!(note(&r.send("boss", cmd), "boss"), "Only an admin can do that.", "{cmd}");
    }
}

#[test]
fn a_shared_set_takes_no_unvouched_chat() {
    let dir = temp("vouched");
    let mut r = Room::new(Config { vouched_only: true, ..config(&dir) });
    r.join("Alice", Some("boss"));
    r.join("Faker", None);
    let out = r.send("Faker", "hi");
    assert!(got(&out, "Alice", "line").is_empty() && note(&out, "Faker").contains("isn't available"));
    assert!(got(&r.send("Alice", "hello"), "Faker", "line").is_empty());
}

#[test]
fn the_fireteam_channel_reaches_the_fireteam_only() {
    let (mut r, _) = trio("fireteam");
    assert_eq!(note(&r.fast("Alice", "fireteam", "anyone?"), "Alice"), NO_FIRETEAM);
    r.world.parties = vec![vec!["Alice", "Bob"]];
    r.now += 40_000;
    let out = r.fast("Alice", "fireteam", "on me");
    assert_eq!((got(&out, "Bob", "line").len(), got(&out, "Cara", "line").len()), (1, 0));
    assert!(out.hub.is_empty());
}

#[test]
fn whispers_and_replies() {
    let (mut r, _) = trio("whisper");
    let out = r.send("Alice", "/w bob psst");
    assert_eq!((got(&out, "Bob", "line")[0]["ch"].as_str(), got(&out, "Cara", "line").len()), (Some("whisper"), 0));
    assert_eq!(got(&out, "Alice", "line")[0]["to"], "Bob");
    assert_eq!(got(&r.send("Bob", "/r yes?"), "Alice", "line")[0]["text"], "yes?");
    assert!(note(&r.send("Alice", "/w Zed hi"), "Alice").contains("isn't on this server set"));
    let out = r.send("Alice", "/g@everyone");
    assert!(note(&out, "Alice").starts_with("Unknown command"), "a mistyped command is not said aloud");
}

#[test]
fn a_slur_is_a_strike_and_three_mute_across_reconnects_and_a_second_pc() {
    let (mut r, dir) = trio("strikes");
    let out = r.send("Bob", "nigger");
    assert_eq!(note(&out, "Bob"), NOT_ALLOWED);
    assert!(got(&out, "Alice", "line").is_empty());
    r.send("Bob", "kys");
    let out = r.send("Bob", "go die");
    assert!(note(&out, "Bob").contains("muted for 10 minutes"), "{}", note(&out, "Bob"));
    assert_eq!(out.hub[0]["mute"]["key"], "t:bob");
    // A new connection, another name, the same tester; then a restart.
    r.join("Bob-2", Some("bob"));
    assert!(note(&r.send("Bob-2", "hi"), "Bob-2").starts_with("You are muted"));
    assert!(note(&r.send("Bob-2", "/w Alice hi"), "Bob-2").starts_with("You are muted"));
    let mut again = Room::new(config(&dir));
    again.join("Bobby", Some("bob"));
    assert!(note(&again.send("Bobby", "hi"), "Bobby").starts_with("You are muted"));
    // Over after ten minutes; the next three the same day cost an hour.
    r.now += STRIKE_MS;
    assert_eq!(got(&r.send("Bob-2", "hi again"), "Alice", "line").len(), 1);
    r.send("Bob-2", "kys");
    r.send("Bob-2", "kys kys");
    assert!(note(&r.send("Bob-2", "die kys"), "Bob-2").contains("muted for 60 minutes"));
    let log = std::fs::read_to_string(dir.join("state.json")).unwrap();
    assert!(!log.contains("kys"), "no chat text on disk");
}

#[test]
fn speed_and_repeats_are_limited_for_lines_commands_and_refusals() {
    let (mut r, _) = trio("speed");
    r.now += 40_000;
    for (i, text) in ["one", "/who", "nigger", "see www.x.com", "five"].iter().enumerate() {
        let out = r.fast("Alice", "global", text);
        assert_ne!(note(&out, "Alice"), "You're sending messages too fast.", "{i}");
    }
    assert_eq!(note(&r.fast("Alice", "global", "six"), "Alice"), "You're sending messages too fast.");
    r.join("Alice", Some("boss"));
    assert_eq!(note(&r.fast("Alice", "global", "seven"), "Alice"), "You're sending messages too fast.", "reconnecting");
    r.now += 2000;
    assert_eq!(got(&r.fast("Alice", "global", "eight"), "Bob", "line").len(), 1);
    r.now += 40_000;
    r.fast("Alice", "global", "same");
    r.now += 3000;
    r.fast("Alice", "global", "Same");
    r.now += 3000;
    assert_eq!(note(&r.fast("Alice", "global", "same"), "Alice"), "You've already said that.");
    let who = r.who.iter().find(|w| w.npid == "Alice").unwrap().clone();
    let hellos = (0..10).map(|_| r.chat.handle(who.clone(), br#"{"mod":"chat","op":"hello"}"#, r.now, &mut r.world).to.len());
    assert!(hellos.filter(|n| *n > 0).count() <= 3, "the history is not sent on demand without end");
}

#[test]
fn oversize_and_odd_messages_are_ignored_or_refused() {
    let (mut r, _) = trio("odd");
    for body in [
        format!(r#"{{"mod":"chat","op":"say","text":"{}"}}"#, "a".repeat(5000)),
        format!(r#"{{"mod":"chat","op":"say","text":{}{}}}"#, "[".repeat(500), "]".repeat(500)),
        r#"{"mod":"other","op":"say","text":"hi"}"#.into(),
        "not json".into(),
    ] {
        assert!(r.raw("Alice", body.as_bytes()).to.is_empty());
    }
    assert!(note(&r.send("Alice", &"é".repeat(201)), "Alice").contains("1 to 200"));
    assert_eq!(got(&r.send("Alice", &"é".repeat(200)), "Bob", "line").len(), 1);
}

#[test]
fn a_personal_mute_holds_for_its_owner_only() {
    let (mut r, _) = trio("personal");
    r.send("Bob", "/mute Alice");
    let out = r.send("Alice", "hello");
    assert_eq!((got(&out, "Bob", "line").len(), got(&out, "Cara", "line").len()), (0, 1));
    r.join("Bob", Some("bob"));
    assert!(got(&r.send("Alice", "still there"), "Bob", "line").is_empty());
    r.send("Bob", "/unmute Alice");
    assert_eq!(got(&r.send("Alice", "back"), "Bob", "line").len(), 1);
}

#[test]
fn join_needs_an_open_fireteam_with_room() {
    let (mut r, _) = trio("join");
    r.world.parties = vec![vec!["Cara"], vec!["Bob"]];
    let out = r.send("Bob", "/join Cara");
    assert!(note(&out, "Bob").contains("isn't open yet") && got(&out, "Bob", "join").is_empty());
    assert!(r.world.invitations.is_empty());
    r.chat.cfg.join = true;
    r.world.parties = vec![];
    assert!(note(&r.send("Bob", "/join Cara"), "Bob").contains("no fireteam"));
    r.world.parties = vec![vec!["Cara", "Dan", "Eve"], vec!["Bob"]];
    let out = r.send("Bob", "/join cara");
    assert_eq!(got(&out, "Bob", "join")[0], &json!({ "op": "join", "session": "session-0", "invitation": "inv-1" }));
    assert_eq!(r.world.invitations, [("session-0".into(), "Cara".into(), "Bob".into())]);
    r.world.closed = true;
    assert!(note(&r.send("Bob", "/join Cara"), "Bob").contains("closed"));
    r.world.closed = false;
    r.world.limit = 3;
    let out = r.send("Bob", "/join Cara");
    assert!(note(&out, "Bob").contains("full") && got(&out, "Bob", "join").is_empty());
    assert!(note(&r.send("Bob", "/join Nobody"), "Bob").contains("isn't on this server set"));
}

#[test]
fn pull_and_goto_work_for_an_admin_only_and_never_past_the_size() {
    let (mut r, _) = trio("pull");
    r.world.parties = vec![vec!["Alice"], vec!["Bob", "Dan"]];
    let out = r.send("Cara", "/pull Bob");
    assert!(note(&out, "Cara").contains("Only an admin") && got(&out, "Bob", "join").is_empty());
    let out = r.send("Alice", "/pull Bob");
    assert_eq!(got(&out, "Bob", "join")[0]["session"], "session-0");
    assert!(note(&out, "Bob").contains("Alice pulled you"));
    r.world.closed = true;
    assert_eq!(got(&r.send("Alice", "/goto Bob"), "Alice", "join")[0]["session"], "session-1");
    r.world.limit = 2;
    assert!(note(&r.send("Alice", "/goto Bob"), "Alice").contains("full"));
    r.world.limit = 1;
    assert!(note(&r.send("Alice", "/pull Bob"), "Alice").contains("full"));
}

#[test]
fn invite_sends_the_games_own_invitation() {
    let (mut r, _) = trio("invite");
    r.world.parties = vec![vec!["Alice"]];
    r.send("Alice", "/invite Bob");
    assert_eq!(r.world.notified, ["Bob"]);
    r.send("Cara", "/mute Alice");
    assert_eq!(note(&r.send("Alice", "/invite Cara"), "Alice"), "Invited Cara.");
    assert_eq!(r.world.notified, ["Bob"]);
}

#[test]
fn admin_mutes_system_lines_and_reports() {
    let (mut r, dir) = trio("admin");
    r.send("Bob", "i am the reported line");
    r.send("Cara", "/w Alice secret between us");
    let out = r.send("Alice", "/modmute Bob 5 being rude");
    assert!(note(&out, "Bob").contains("5 minutes"));
    assert!(note(&r.send("Bob", "hi"), "Bob").starts_with("You are muted"));
    r.send("Alice", "/modunmute Bob");
    assert_eq!(got(&r.send("Bob", "free"), "Alice", "line").len(), 1);
    let out = r.send("Alice", "/say restart soon");
    assert_eq!(got(&out, "Cara", "line")[0]["ch"], "system");
    assert_eq!(note(&r.send("Bob", "/report Cara ../../etc rude"), "Bob"), "Reported Cara. Thank you.");
    let files: Vec<_> = std::fs::read_dir(dir.join("reports")).unwrap().map(|f| f.unwrap().path()).collect();
    assert_eq!(files.len(), 1);
    assert!(files[0].file_name().unwrap().to_str().unwrap().starts_with("report-"));
    let report = std::fs::read_to_string(&files[0]).unwrap();
    assert!(report.contains("i am the reported line") && !report.contains("secret between us"), "{report}");
    for _ in 0..2 {
        r.send("Bob", "/report Cara again");
    }
    assert!(note(&r.send("Bob", "/report Cara more"), "Bob").contains("enough"));
}

#[test]
fn a_full_report_folder_takes_no_more() {
    let dir = temp("full");
    for i in 0..REPORTS_MAX {
        std::fs::write(dir.join(format!("{i}")), b"").unwrap();
    }
    assert!(!write_report(&dir, &dir.join("report-x.json"), "-x.json", &json!({})).unwrap());
}

#[test]
fn an_unreadable_state_file_is_not_written_over() {
    let dir = temp("broken");
    std::fs::write(dir.join("state.json"), b"{broken").unwrap();
    let mut r = Room::new(config(&dir));
    r.join("Alice", Some("boss"));
    r.join("Bob", Some("bob"));
    r.send("Alice", "/modmute Bob 5 x");
    assert_eq!(std::fs::read(dir.join("state.json")).unwrap(), b"{broken");
}

#[test]
fn what_another_server_set_sends_is_checked_again() {
    let (mut r, _) = trio("hub");
    let out = r.chat.hub_line(br#"{"line":{"from":"Far\u202e","title":null,"text":"hi there","npid":"Far","key":"t:far"}}"#, r.now);
    assert_eq!(got(&out, "Bob", "line")[0]["from"], "Far");
    assert!(out.hub.is_empty(), "not passed on again");
    for bad in [r#"{"line":{"from":"Far","text":"kys","npid":"Far","key":"t:far"}}"#, r#"{"line":{"from":"Far","text":"www.x.com","npid":"Far","key":"t:far"}}"#, "junk"] {
        assert!(r.chat.hub_line(bad.as_bytes(), r.now).to.is_empty(), "{bad}");
    }
    let mute = json!({ "mute": { "key": "t:bob", "name": "Bob", "until": r.now + 60_000 } });
    r.chat.hub_line(mute.to_string().as_bytes(), r.now);
    assert!(note(&r.fast("Bob", "global", "hi"), "Bob").starts_with("You are muted"));
    r.chat.hub_line(br#"{"unmute":"t:bob"}"#, r.now);
    assert_eq!(got(&r.send("Bob", "hi"), "Alice", "line").len(), 1);
}

#[test]
fn a_datagram_or_seat_line_without_the_sets_secret_is_not_taken() {
    let sender = |secret: Option<&str>| Sender { npid: "A".into(), tester: None, conn: 1, secret: secret.map(str::to_owned) };
    assert!(from_shadnet(&sender(Some("s3")), Some("s3")) && from_shadnet(&sender(None), None));
    assert!(!from_shadnet(&sender(Some("no")), Some("s3")) && !from_shadnet(&sender(None), Some("s3")));
}

#[test]
fn the_history_fits_one_message() {
    let (mut r, _) = trio("fit");
    let long = "\u{1F600}".repeat(200);
    for i in 0..HISTORY_LINES {
        r.send(["Alice", "Bob"][i % 2], &format!("{i}{}", &long[..4 * 190]));
    }
    r.now += 40_000;
    let out = r.raw("Cara", br#"{"mod":"chat","op":"hello"}"#);
    let history = got(&out, "Cara", "history")[0];
    assert!(history.to_string().len() <= REPLY_MAX && !history["lines"].as_array().unwrap().is_empty());
}

#[test]
fn the_committed_tables_give_activity_sizes() {
    let framework = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../fixtures/56578/activities");
    let limits = activity_limits(&framework);
    assert!(limits.len() > 100);
    assert!(limits.values().all(|m| (1..=FIRETEAM_MAX).contains(m)));
    assert!(limits.values().any(|m| *m == 3) && limits.values().any(|m| *m == 6));
}

/// Two clients on a real shadnet-server: their messages reach the chat, and its answers reach their sockets.
#[tokio::test]
async fn two_clients_on_shadnet_server_chat() {
    use shadnet_server::{identity, registry::ServerState, session::Session};
    use shadnet_wire::{read_packet, Command};
    use tokio::io::AsyncWriteExt;

    let responder = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
    let mut state = ServerState::new(identity::ServerConfig {
        identity: identity::Identity { npid: "D1Guardian".into(), user_id: 1, token: "t".into(), avatar_url: "u".into() },
        matching2_enabled: false,
        rooms_enabled: false,
        identity_mode: identity::IdentityMode::PerClient,
        peer_port: 3074,
        signaling_udp: false,
    });
    let out = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
    out.connect(responder.local_addr().unwrap()).unwrap();
    state.mods = Some(out);
    state.seat_secret = Some("s3".into());
    let state = Arc::new(state);
    let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
    let addr = listener.local_addr().unwrap();
    let st = state.clone();
    tokio::spawn(async move {
        loop {
            let (stream, peer) = listener.accept().await.unwrap();
            tokio::spawn(Session::run_vouched(stream, peer, st.clone()));
        }
    });

    let request = |command: u16, body: &[u8]| {
        let mut p = vec![0u8];
        p.extend_from_slice(&command.to_le_bytes());
        p.extend_from_slice(&((shadnet_wire::HEADER_SIZE + 4 + body.len()) as u32).to_le_bytes());
        p.extend_from_slice(&1u64.to_le_bytes());
        p.extend_from_slice(&(body.len() as u32).to_le_bytes());
        p.extend_from_slice(body);
        p
    };
    let mut clients = Vec::new();
    for name in ["Alice", "Bob"] {
        let mut s = tokio::net::TcpStream::connect(addr).await.unwrap();
        s.write_all(format!("{{\"name\":\"{name}\",\"tester\":\"{}\",\"secret\":\"s3\"}}\n", name.to_lowercase()).as_bytes()).await.unwrap();
        read_packet(&mut s).await.unwrap();
        // LoginRequest: field 1 is the npid.
        let login = [&[0x0A, name.len() as u8][..], name.as_bytes()].concat();
        s.write_all(&request(Command::Login as u16, &login)).await.unwrap();
        assert_eq!(read_packet(&mut s).await.unwrap().payload[0], 0, "{name} signs in");
        clients.push(s);
    }

    let mut chat = Chat::new(Config::default());
    let mut world = fake();
    let mut buf = [0u8; 8192];
    let script = [
        (0, r#"{"mod":"chat","op":"hello","v":1}"#),
        (1, r#"{"mod":"chat","op":"hello","v":1}"#),
        (0, r#"{"mod":"chat","op":"say","ch":"global","text":"fuck, Atheon","n":1}"#),
        (1, r#"{"mod":"chat","op":"say","ch":"global","text":"nigger","n":2}"#),
        (1, r#"{"mod":"chat","op":"say","ch":"global","text":"ready","n":3}"#),
    ];
    for (i, body) in script {
        clients[i].write_all(&request(shadnet_wire::MOD_MESSAGE_COMMAND, body.as_bytes())).await.unwrap();
        let n = tokio::time::timeout(Duration::from_secs(10), responder.recv(&mut buf)).await.unwrap().unwrap();
        let (sender, message) = parse_datagram(&buf[..n]).unwrap();
        assert!(sender.tester.is_some());
        for (to, message) in chat.handle(sender, message, now_ms(), &mut world).to {
            assert!(state.push_to(&to, shadnet_wire::encode_mod_message(message.to_string().as_bytes())));
        }
    }

    let mut heard = [Vec::new(), Vec::new()];
    for (i, client) in clients.iter_mut().enumerate() {
        while let Ok(Ok(p)) = tokio::time::timeout(Duration::from_millis(500), read_packet(client)).await {
            if p.command == shadnet_wire::MOD_MESSAGE_NOTIFICATION {
                let v: Value = serde_json::from_slice(shadnet_wire::extract_blob(&p.payload, 0).unwrap()).unwrap();
                if v["op"] == "line" || v["op"] == "note" {
                    heard[i].push((v["from"].as_str().unwrap_or("-").to_owned(), v["text"].as_str().unwrap().to_owned()));
                }
            }
        }
    }
    let line = |from: &str, text: &str| (from.to_owned(), text.to_owned());
    let masked = heard[0][0].1.clone();
    assert!(masked.contains('*') && masked.ends_with(", Atheon"), "{masked}");
    assert_eq!(heard[0], [line("Alice", &masked), line("Bob", "ready")]);
    assert_eq!(heard[1], [line("Alice", &masked), line("-", NOT_ALLOWED), line("Bob", "ready")]);
}
