// What the fireteam sessions, the friends list, presence and invitations say to the backend and read back
// (session_messages.h, friend_messages.h, invitation_messages.h, json_look.h): ids, names, whole, cut and wrong answers;
// and which invitation the player is asked about, for how long, and how the controller answers.
#include <cstdio>
#include <cstring>

#include "../src/friend_messages.h"
#include "../src/invitation_messages.h"
#include "../src/session_messages.h"

using namespace d1::session_messages;
static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))

static void invitation_messages() {
    using namespace d1::invitation_messages;
    const std::string one = "D1B-00000001-0000-0000-0000-000000000001", two = "D1B-00000002-0000-0000-0000-000000000002";
    const auto text = [](const std::string& number, const std::string& from, const std::string& session) {
        return "{\"invitationId\":\"" + number + "\",\"onlineId\":\"" + from + "\",\"sessionId\":\"" + session + "\"}";
    };
    const std::string list = "{\"invitations\":[" + text("7", "lizard", one) + "," + text("8", "guardian2", two) + "]}";
    const auto all = invitations(list, "me");
    CHECK(all.size() == 2 && all[0].number == "7" && all[0].from == "lizard" && all[0].session == one && all[1].number == "8" && all[1].from == "guardian2");
    CHECK(invitations(list, "lizard").size() == 1 && invitations("{}", "me").empty() && invitations("", "me").empty());
    for (size_t n = 0; n < list.size(); ++n)  // cut anywhere: only whole ones
        for (const Invitation& i : invitations(std::string_view(list).substr(0, n), "me")) CHECK(i.number.size() == 1 && is_session_id(i.session));
    CHECK(invitation(text("18446744073709551615", "a", one), "me"));
    for (const auto& bad : {text("", "a", one), text("1/../2", "a", one), text("-1", "a", one), text("184467440737095516150", "a", one), text("1", "", one),
                            text("1", "a b", one), text("1", "a_name_that_is_long", one), text("1", "me", one), text("1", "a", ""), text("1", "a", one + "0"),
                            text("1", "a", "../../v1/x"), std::string("{\"invitationId\":1,\"onlineId\":\"a\"}")})
        CHECK(!invitation(bad, "me"));
    std::string many = "{\"invitations\":[";
    for (int i = 0; i < 1000; ++i) many += (i ? "," : "") + text(std::to_string(i), "a", one);
    CHECK(invitations(many + "]}", "me").size() == kMost);
    CHECK(invite_body("lizard") == "{\"to\":\"lizard\"}");

    const auto e = event_of({"18446744073709551615", "0123456789abcdef", one});
    const auto at = [&](size_t o) { return std::string(reinterpret_cast<const char*>(e.data()) + o); };
    CHECK(e.size() == 0x8c && at(0) == one && at(0x30) == "18446744073709551615" && e[0x70] == 1 && at(0x78) == "0123456789abcdef");

    // ---- whom the player is asked about
    const Time t{seconds(1000)};
    const Invitation a{"7", "lizard", one}, b{"8", "guardian2", two}, again{"9", "lizard", one};
    {
        Desk d;
        CHECK(!d.show(t, true) && !d.asking(t) && !d.answer(true, t));
        d.heard({a, b}, t);
        CHECK(!d.show(t, false) && !d.asking(t));  // (loading, or another card is up)
        CHECK(d.show(t, true) && d.since() == t && !d.asking(t) && !d.answer(true, t + milliseconds(499)));
        CHECK(d.asking(t + milliseconds(500)) && !d.show(t + seconds(3), false) && d.asking(t + seconds(3)));
        const Invitation* const shown = d.show(t + seconds(6), true);  // its card has gone: again
        CHECK(shown && shown->number == "7" && d.since() == t);
        const auto yes = d.answer(true, t + seconds(7));
        CHECK(yes && yes->number == "7" && !d.answer(true, t + seconds(7)));  // once
        d.heard({a, b}, t + seconds(8));                                      // (asked for before the backend had the answer)
        const Invitation* const next = d.show(t + seconds(12), true);
        CHECK(next && next->number == "8" && !d.answer(true, t + seconds(12)) && d.answer(true, t + seconds(13)));
        CHECK(!d.show(t + seconds(20), true));
        d.heard({again}, t + seconds(20));  // (one was accepted: the next from that player is shown)
        const Invitation* const later = d.show(t + seconds(20), true);
        CHECK(later && later->number == "9");
    }
    {  // unanswered: gone after its time, the last card with it, and not shown again
        Desk d;
        d.heard({a}, t);
        CHECK(d.show(t, true) && d.show(t + milliseconds(24500), true) && !d.show(t + milliseconds(24501), true) && !d.asking(t + milliseconds(24502)));
        d.heard({a}, t + seconds(40));
        CHECK(!d.show(t + seconds(40), true));
        d.heard({a, again}, t + seconds(45));  // another from the same player is
        const Invitation* const next = d.show(t + seconds(45), true);
        CHECK(next && next->number == "9");
        CHECK(!d.show(t + seconds(74), false) && d.asking(t + milliseconds(74999)) && !d.asking(t + seconds(75)) && !d.answer(true, t + seconds(75)) && !d.show(t + seconds(75), true));
    }
    {  // withdrawn, and refused: nothing of that player's for a while
        Desk d;
        d.heard({a}, t), d.show(t, true);
        d.heard({}, t + seconds(5));
        CHECK(!d.asking(t + seconds(5)) && !d.show(t + seconds(6), true));
        d.heard({b}, t + seconds(10)), d.show(t + seconds(10), true);
        const auto no = d.answer(false, t + seconds(11));
        CHECK(no && no->number == "8");
        const Invitation b2{"10", "guardian2", two};
        d.heard({b2, again}, t + seconds(20));
        const Invitation* const next = d.show(t + seconds(20), true);
        CHECK(next && next->number == "9" && d.answer(true, t + seconds(21)) && !d.show(t + seconds(22), true));
        d.heard({b2}, t + seconds(70));
        CHECK(!d.show(t + seconds(70), true));
        d.heard({b2}, t + seconds(71));
        CHECK(d.show(t + seconds(71), true));
    }
    {  // ---- the D-pad
        HeldAnswer h;
        const auto ms = [&](int n) { return t + milliseconds(n); };
        CHECK(!h.read(true, false, false, ms(0)) && !h.read(true, false, true, ms(10)) && !h.read(true, false, true, ms(5000)));  // held before
        CHECK(!h.read(false, false, true, ms(5010)) && !h.read(true, false, true, ms(5020)) && !h.read(true, false, true, ms(6019)));
        const auto yes = h.read(true, false, true, ms(6020));
        CHECK(yes && *yes && !h.read(true, false, true, ms(9000)));  // once
        CHECK(!h.read(false, false, true, ms(9010)) && !h.read(true, false, true, ms(9020)) && !h.read(false, false, true, ms(9900)));  // short
        CHECK(!h.read(true, false, true, ms(9910)) && !h.read(false, true, true, ms(10500)) && !h.read(false, true, true, ms(11499)));  // turned
        const auto no = h.read(false, true, true, ms(11500));
        CHECK(no && !*no);
        CHECK(!h.read(false, false, true, ms(12000)) && !h.read(true, false, true, ms(12010)) && !h.read(true, true, true, ms(12500)) &&
              !h.read(true, false, true, ms(14000)));  // both is neither
        CHECK(!h.read(false, false, true, ms(15000)) && !h.read(true, false, true, ms(15010)) && !h.read(true, false, false, ms(15500)) &&
              !h.read(true, false, true, ms(17000)));  // the question went
    }
}

int main() {
    invitation_messages();
    const std::string id = "D1B-0000002A-0000-0000-0000-00000000002A";
    CHECK(is_session_id(id) && is_session_id("d1b-0000002a-0000-0000-0000-00000000002a"));
    CHECK(backend_id("d1b-0000002a-0000-0000-0000-00000000002a") == id);
    CHECK(!is_session_id("") && !is_session_id(id + "0") && !is_session_id(id.substr(1)));
    for (size_t i = 0; i < id.size(); ++i)
        for (const char c : {'/', '.', 'g', '\0', ' ', '%'}) {
            std::string x = id;
            x[i] = c;
            CHECK(!is_session_id(x));
        }
    CHECK(is_player_name("Guardian") && is_player_name("a-B_9") && is_player_name("0123456789abcdef"));
    CHECK(!is_player_name("") && !is_player_name("0123456789abcdefg") && !is_player_name("a b") && !is_player_name("a/b") && !is_player_name("\xc3\xa9"));

    CHECK(new_session("{\"sessionId\":\"" + id + "\"}") == id && new_session("{ \"sessionId\" :\n \"" + id + "\" }") == id);
    for (const char* bad : {"", "{}", "{\"sessionId\"", "{\"sessionId\":", "{\"sessionId\":5}", "{\"sessionId\":\"", "{\"sessionId\":\"../x\"}",
                            "{\"sessionId\":\"D1B-0000002A-0000-0000-0000-0000000\\u0030\"}"})
        CHECK(new_session(bad).empty());

    const std::string two = R"({"members":[{"onlineId":"lizard","platform":"PS4"},{"onlineId":"guardian2","platform":"PS4"}],"sessionCreator":"lizard","x":{"onlineId":"other"}})";
    CHECK(last_member(two, "") == "guardian2" && last_member(two, "guardian2") == "lizard" && last_member(two, "lizard") == "guardian2");
    CHECK(last_member(R"({"members":[]})", "").empty() && last_member(R"({"members":[{"onlineId":"me"}]})", "me").empty());
    CHECK(last_member(R"({"members":[{"onlineId":"a/b"},{"onlineId":"name_too_long_for_one"}]})", "").empty());
    CHECK(last_member(R"({"members":5,"onlineId":"x"})", "").empty() && last_member("", "").empty() && last_member("{}", "").empty());
    for (size_t n = 0; n < two.size(); ++n) {  // cut anywhere: nothing read past the end, and only whole names
        const std::string name = last_member(two.substr(0, n), "");
        CHECK(name.empty() || name == "lizard" || name == "guardian2");
    }

    uint8_t keys[kKeys];
    for (size_t i = 0; i < kKeys; ++i) keys[i] = uint8_t(i * 7);
    keys[kKeys - 2] = '\r', keys[kKeys - 1] = '\n';  // (the backend drops one line end after the data: ours, not the keys')
    const std::string body = new_session_body(keys), mark = std::string("--") + kBoundary;
    const size_t second = body.find(mark, 1), data = body.find("\r\n\r\n", second) + 4, end = body.find(mark, second + 1);
    CHECK(body.rfind(mark, 0) == 0 && body.substr(end) == mark + "--\r\n");
    CHECK(body.find("Content-Description: session-data\r\n", second) < data);
    CHECK(end - data == kKeys + 2 && !std::memcmp(body.data() + data, keys, kKeys) && body.compare(end - 2, 2, "\r\n") == 0);
    CHECK(body.find("\r\n\r\n{}\r\n") < second);
    // ---- friends and presence
    using namespace d1::friend_messages;
    for (size_t n = 0; n <= kMostPresence; ++n) {
        std::vector<uint8_t> data(n);
        for (size_t i = 0; i < n; ++i) data[i] = uint8_t(i * 37 + n);
        CHECK(from_base64(base64(data.data(), n)) == data);
    }
    const uint8_t man[] = {'M', 'a', 'n'};
    CHECK(base64(man, 3) == "TWFu" && base64(man, 2) == "TWE=" && base64(man, 1) == "TQ==" && presence_body(man, 3) == "{\"gameData\":\"TWFu\"}");
    for (const char* bad : {"", "T", "TWF", "TW=u", "T===", "====", "TWF!", "TWFuTQ=", "TWFu\nTQ="}) CHECK(from_base64(bad).empty());
    CHECK(from_base64(std::string(172, 'A')).empty() && from_base64(std::string(176, 'A')).empty() && from_base64(std::string(168, 'A')).size() == 126);

    const std::string list = R"({"friendList":[{"avatarUrl":"","npId":"lizard@d1.us","onlineId":"lizard","presence":{"primaryInfo":{"gameData":"TWFu","gameStatus":"a } ] \" {","onlineStatus":"online","platformInfoList":[{"onlineStatus":"online"}]}}},{"onlineId":"me","presence":{}}, {"onlineId":"away","presence":{"primaryInfo":{"onlineStatus":"offline"}}},{"onlineId":"bad name"}],"size":4,"start":0,"totalResults":4})";
    const auto all = friends(list, "me", 2000);
    CHECK(all.size() == 2 && all[0].name == "lizard" && all[0].online && all[0].presence == std::vector<uint8_t>(man, man + 3));
    CHECK(all[1].name == "away" && !all[1].online && all[1].presence.empty());
    CHECK(friends(list, "", 2).size() == 2 && friends(list, "", 2000).size() == 3 && friends("{\"friendList\":[]}", "", 9).empty() && friends("{}", "", 9).empty());
    for (size_t n = 0; n < list.size(); ++n) CHECK(friends(std::string(list, 0, n), "me", 2000).size() <= 2);
    std::string deep = "{\"friendList\":";
    for (int i = 0; i < 100000; ++i) deep += "[{";
    CHECK(friends(deep, "", 9).empty() && d1::json_look::objects_in("{\"a\":[{\"x\":\"\\", "a").empty());
    std::printf(g_failed ? "%d failed\n" : "session, friend and invitation messages: all well\n", g_failed);
    return g_failed != 0;
}
