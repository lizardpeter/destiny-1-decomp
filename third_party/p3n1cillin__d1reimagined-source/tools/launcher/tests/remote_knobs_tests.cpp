// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Unit tests for the client knobs document (src/remote_knobs.h): the address, key and value validation, the deny rules, the entry limit,
// the version rule, the cached fallback, the precedence of the tester's own knobs, and the settings file the session script reads.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "remote_knobs.h"

namespace {

int failures = 0;
void expect(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)

// Every name the tests use is allowed, so the other rules (key, value, deny, limit, version) are what these tests exercise; the allow list has its own.
std::set<std::string> allowAll() {
    std::set<std::string> a = {"D1_GROUND_CAST_INLINE", "D1_OTHER", "D1_BADVAL", "D1_UPDATE_API", "D1_NUM", "D1_GOOD", "D1_DATA_DIR", "D1_A",
                               "D1_B", "D1_OK", "D1_V", "D1_LAUNCHER_X", "D1_SERVER_ADDR", "D1_MY_KEY"};
    for (int i = 0; i < 70; ++i) a.insert("D1_K" + std::to_string(i));
    return a;
}
d1l::ClientKnobs pk(std::string_view text) { return d1l::parseClientKnobs(text, allowAll()); }
d1l::ResolvedKnobs rk(std::string_view f, std::string_view c) { return d1l::resolveClientKnobs(f, c, allowAll()); }

bool keyOk(const std::string& k) {
    std::string why;
    return d1l::remoteKeyAllowed(k, why);
}
bool valueOk(const std::string& v) {
    std::string why;
    return d1l::remoteValueAllowed(v, why);
}
bool has(const std::vector<std::pair<std::string, std::string>>& v, const std::string& k, const std::string& val) {
    for (const auto& kv : v) {
        if (kv.first == k && kv.second == val) return true;
    }
    return false;
}

void address() {
    EXPECT(d1l::clientKnobsUrl("https://d1reimagined.com/api/releases/latest", "") == "https://d1reimagined.com/api/client-knobs");
    EXPECT(d1l::clientKnobsUrl("http://127.0.0.1:8080/api/releases/latest", "") == "http://127.0.0.1:8080/api/client-knobs");
    EXPECT(d1l::clientKnobsUrl("https://d1reimagined.com", "") == "https://d1reimagined.com/api/client-knobs");
    EXPECT(d1l::clientKnobsUrl("https://d1reimagined.com/api/releases/latest", "http://localhost:9/k") == "http://localhost:9/k");
    EXPECT(d1l::clientKnobsUrl("https://d1reimagined.com/api/releases/latest", "http://example.com/k").empty());  // plain http only to localhost
    EXPECT(d1l::clientKnobsUrl("nonsense", "").empty());
    EXPECT(d1l::clientKnobsUrl("http://example.com/api/releases/latest", "").empty());
}

void keysAndValues() {
    EXPECT(keyOk("D1_GROUND_CAST_INLINE"));
    EXPECT(keyOk("D1_A"));
    EXPECT(keyOk("D1_FPS_FAST_GUARD"));
    EXPECT(keyOk("D1_" + std::string(60, 'A')));
    EXPECT(!keyOk("D1_" + std::string(61, 'A')));
    EXPECT(!keyOk("D1_"));
    EXPECT(!keyOk("d1_some"));
    EXPECT(!keyOk("D1_some"));
    EXPECT(!keyOk("D2_SOME"));
    EXPECT(!keyOk("D1_SOME-KNOB"));
    EXPECT(!keyOk("D1_SOME KNOB"));
    EXPECT(!keyOk("D1_SOME\n"));
    EXPECT(!keyOk(""));
    // denied
    for (const char* k : {"D1_UPDATE_API", "D1_CLIENT_KNOBS_URL", "D1_NO_REMOTE_KNOBS", "D1_NO_UPDATE_CHECK", "D1_LAUNCHER_AUTO_REPORTS",
                          "D1_LAUNCHER_X", "D1_RELAY_URL", "D1_REPO", "D1_ROOT", "D1_EMU_PATH", "D1_DATA_DIR", "D1_BOOT_HOST", "D1_SERVER_ADDR",
                          "D1_TESTER_KEY", "D1_AUTH_TOKEN", "D1_EBOOT_EXE", "D1_PRE_CMD", "D1_PLAYTRACE_DIR"}) {
        EXPECT(!keyOk(k));
    }
    EXPECT(valueOk(""));
    EXPECT(valueOk("1"));
    EXPECT(valueOk("Ab_0.1,2+4-5"));
    EXPECT(!valueOk("a:b"));
    EXPECT(valueOk(std::string(64, 'a')));
    EXPECT(!valueOk(std::string(65, 'a')));
    EXPECT(!valueOk("a b"));
    EXPECT(!valueOk("C:\\x"));
    EXPECT(!valueOk("a/b"));
    EXPECT(!valueOk("a=b"));
    EXPECT(!valueOk("a;b"));
    EXPECT(!valueOk("a\n"));
    EXPECT(!valueOk("\"q\""));
}

void documents() {
    const d1l::ClientKnobs good = pk(R"({"version": 1, "env": {"D1_GROUND_CAST_INLINE": "1", "D1_OTHER": ""}, "extra": [1,2]})");
    EXPECT(good.usable);
    EXPECT(good.accepted.size() == 2);
    EXPECT(has(good.accepted, "D1_GROUND_CAST_INLINE", "1"));
    EXPECT(has(good.accepted, "D1_OTHER", ""));
    EXPECT(good.dropped.empty());

    // bad key, bad value, denied key, non-string value: dropped one by one, the rest stay
    const d1l::ClientKnobs mixed = pk(
        R"({"version":1,"env":{"d1_low":"1","D1_BADVAL":"a b","D1_UPDATE_API":"http://x","D1_NUM":1,"D1_GOOD":"yes","D1_DATA_DIR":"x"}})");
    EXPECT(mixed.usable);
    EXPECT(mixed.accepted.size() == 1 && has(mixed.accepted, "D1_GOOD", "yes"));
    EXPECT(mixed.dropped.size() == 5);
    for (const std::string& line : mixed.dropped) EXPECT(line.find("a b") == std::string::npos && line.find("http://x") == std::string::npos);  // never the value

    // version
    EXPECT(!pk(R"({"version":2,"env":{"D1_A":"1"}})").usable);
    EXPECT(!pk(R"({"version":0,"env":{"D1_A":"1"}})").usable);
    EXPECT(!pk(R"({"version":"1","env":{"D1_A":"1"}})").usable);
    EXPECT(!pk(R"({"version":1.5,"env":{"D1_A":"1"}})").usable);
    EXPECT(!pk(R"({"env":{"D1_A":"1"}})").usable);
    EXPECT(pk(R"({"version":2,"env":{"D1_A":"1"}})").accepted.empty());
    // shape
    EXPECT(!pk(R"({"version":1})").usable);
    EXPECT(!pk(R"({"version":1,"env":[]})").usable);
    EXPECT(!pk("[]").usable);
    EXPECT(!pk("not json").usable);
    EXPECT(!pk("").usable);
    EXPECT(pk(R"({"version":1,"env":{}})").usable);
    // twice
    const d1l::ClientKnobs twice = pk(R"({"version":1,"env":{"D1_A":"1","D1_A":"2"}})");
    EXPECT(twice.accepted.size() == 1 && twice.dropped.size() == 1);

    // the limit: 64 entries are taken, the 65th and later are dropped
    std::string many = R"({"version":1,"env":{)";
    for (int i = 0; i < 70; ++i) many += std::string(i ? "," : "") + "\"D1_K" + std::to_string(i) + "\":\"1\"";
    many += "}}";
    const d1l::ClientKnobs lim = pk(many);
    EXPECT(lim.usable && lim.accepted.size() == 64 && lim.dropped.size() == 6);
    EXPECT(has(lim.accepted, "D1_K63", "1") && !has(lim.accepted, "D1_K64", "1"));

    // a document over the size cap
    EXPECT(!pk(std::string(d1l::kClientKnobsMaxBytes + 1, ' ')).usable);
}

void allowList() {
    const std::set<std::string> a = d1l::parseAllowList("\xEF\xBB\xBF# comment\nD1_ONE   # #73 why\r\n  D1_TWO\t\nnot a key\nd1_low\nD1_UPDATE_API\nD1_BAD-KEY\n\n#D1_COMMENTED\n");
    EXPECT(a == std::set<std::string>({"D1_ONE", "D1_TWO"}));
    EXPECT(d1l::parseAllowList("").empty());

    const std::string text = R"({"version":1,"env":{"D1_ONE":"1","D1_TWO":"x","D1_SERVERS":"hosted","D1_PLAYTRACE":"1"}})";
    // a knob that is not on the list is dropped and logged as "not allowed"
    const d1l::ClientKnobs k = d1l::parseClientKnobs(text, a);
    EXPECT(k.usable && k.accepted.size() == 2 && has(k.accepted, "D1_ONE", "1") && has(k.accepted, "D1_TWO", "x"));
    EXPECT(k.dropped.size() == 2);
    for (const std::string& d : k.dropped) EXPECT(d.find("not allowed") != std::string::npos);
    // no list (a missing file): nothing is allowed, the document is still "usable" but empty
    const d1l::ClientKnobs none = d1l::parseClientKnobs(text, {});
    EXPECT(none.usable && none.accepted.empty() && none.dropped.size() == 4);
    // the cache is held to today's list: a knob that left the list is not applied from an old cache
    const d1l::ResolvedKnobs r = d1l::resolveClientKnobs("", text, {"D1_ONE"});
    EXPECT(r.source == "cache" && r.knobs.accepted.size() == 1 && has(r.knobs.accepted, "D1_ONE", "1"));
    // the second layer still applies to a listed name
    const d1l::ClientKnobs layered = d1l::parseClientKnobs(R"({"version":1,"env":{"D1_ONE":"a b","D1_UPDATE_API":"1"}})", {"D1_ONE", "D1_UPDATE_API"});
    EXPECT(layered.accepted.empty() && layered.dropped.size() == 2);
    // a key twice: the first counts
    const d1l::ClientKnobs twice = d1l::parseClientKnobs(R"({"version":1,"env":{"D1_ONE":"1","D1_ONE":"2"}})", {"D1_ONE"});
    EXPECT(twice.accepted.size() == 1 && has(twice.accepted, "D1_ONE", "1"));
}

// The allow file that ships in the release.
void shippedAllowFile() {
#ifdef D1L_ALLOW_FILE
    std::ifstream in(D1L_ALLOW_FILE, std::ios::binary);
    EXPECT(in.good());
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    const std::set<std::string> names = d1l::parseAllowList(text);
    EXPECT(names.size() >= 8);
    for (const char* must : {"D1_GROUND_CAST_INLINE", "D1_CAST_OUT_GUARD", "D1_STALE_NODE_GUARD", "D1_HANDLE_UNHOOK_GUARD", "D1_DEVICE_ORDERS_ALL"}) EXPECT(names.count(must) == 1);
    // every name line parses (none was silently ignored) and carries a reason comment
    std::size_t lines = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        const std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (line.empty() || line[0] == '#') continue;
        ++lines;
        EXPECT(line.find("# ") != std::string::npos);
    }
    EXPECT(lines == names.size());
    static const char* const banned[] = {"PATH", "DIR", "ROOT", "REPO", "URL", "API", "HOST", "ADDR", "KEY", "TOKEN", "EXE", "CMD", "FILE", "LOG", "DUMP",
                                         "HOME", "SCRIPT", "PORT", "SERVERS", "RELAY", "UPLOAD", "PLAYTRACE", "PLAYER", "TRACE", "BIN", "EBOOT", "SRC", "DATA"};
    for (const std::string& n : names) {
        std::string why;
        EXPECT(keyOk(n));
        for (const char* w : banned) EXPECT(n.find(w) == std::string::npos);
        EXPECT(n.size() < 4 || n.compare(n.size() - 4, 4, "_OUT") != 0);  // "OUT" as a word is a file output; CAST_OUT_GUARD is a guard
        EXPECT(n.rfind("D1_LAUNCHER_", 0) != 0);
    }
#else
    std::puts("remote_knobs_tests: D1L_ALLOW_FILE not set, the shipped allow file was not checked");
#endif
}

void cacheFallback() {
    const std::string good = R"({"version":1,"env":{"D1_A":"1"}})";
    const std::string cached = R"({"version":1,"env":{"D1_B":"2"}})";
    // the server answered: its document, and it becomes the cache
    d1l::ResolvedKnobs r = rk(good, cached);
    EXPECT(r.source == "server" && has(r.knobs.accepted, "D1_A", "1") && r.cacheToWrite == good);
    // no answer: the cache, which is not rewritten
    r = rk("", cached);
    EXPECT(r.source == "cache" && has(r.knobs.accepted, "D1_B", "2") && r.cacheToWrite.empty());
    // an unusable answer (version 2) falls back to the cache and never replaces it
    r = rk(R"({"version":2,"env":{"D1_A":"1"}})", cached);
    EXPECT(r.source == "cache" && r.cacheToWrite.empty() && !r.notes.empty());
    r = rk("garbage", cached);
    EXPECT(r.source == "cache" && r.cacheToWrite.empty());
    // nothing at all
    r = rk("", "");
    EXPECT(r.source == "none" && r.knobs.accepted.empty() && r.cacheToWrite.empty());
    // a damaged or hand-edited cache is validated like a fresh document
    r = rk("", R"({"version":1,"env":{"D1_UPDATE_API":"https://evil.example","D1_OK":"1"}})");
    EXPECT(r.source == "cache" && r.knobs.accepted.size() == 1 && has(r.knobs.accepted, "D1_OK", "1"));
    r = rk("", "broken");
    EXPECT(r.source == "none");
}

void precedence() {
    const std::vector<std::pair<std::string, std::string>> accepted = {{"D1_A", "1"}, {"D1_B", "2"}, {"D1_C", ""}};
    std::vector<std::string> skipped;
    // D1_B is set by the tester (process environment or launcher.env): the remote one is not applied
    const auto applied = d1l::applyPrecedence(accepted, [](const std::string& k) { return k == "D1_B" || k == "D1_C"; }, &skipped);
    EXPECT(applied.size() == 1 && has(applied, "D1_A", "1"));
    EXPECT(skipped.size() == 2 && skipped[0] == "D1_B" && skipped[1] == "D1_C");
    EXPECT(d1l::applyPrecedence(accepted, nullptr).size() == 3);

    // the file the script reads: the tester's own text first and unchanged, the remote ones after
    const std::string env = "# mine\nD1_B=9\n";
    const std::string merged = d1l::settingsWithRemote(env, applied);
    EXPECT(merged.rfind(env, 0) == 0);
    EXPECT(merged.find("\nD1_A=1\n") != std::string::npos);
    EXPECT(merged.find("D1_B=2") == std::string::npos);
    EXPECT(d1l::settingsWithRemote(env, {}) == env);
    EXPECT(d1l::settingsWithRemote("D1_X=1", applied).find("D1_X=1\n#") == 0);  // a missing final newline is added
}

}  // namespace

int main() {
    address();
    keysAndValues();
    documents();
    allowList();
    shippedAllowFile();
    cacheFallback();
    precedence();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("remote_knobs_tests: all passed");
    return 0;
}
