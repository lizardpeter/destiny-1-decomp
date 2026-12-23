// What the fireteam sessions, the friends list and presence say to the backend and read back (session_messages.h,
// friend_messages.h, json_look.h): ids, names, whole, cut and wrong answers.
#include <cstdio>
#include <cstring>

#include "../src/friend_messages.h"
#include "../src/session_messages.h"

using namespace d1::session_messages;
static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))

int main() {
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
    std::printf(g_failed ? "%d failed\n" : "session and friend messages: all well\n", g_failed);
    return g_failed != 0;
}
