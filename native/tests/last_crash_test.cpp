// Windows' crash events, as XML (last_crash.h): what is taken from them.
#include "last_crash.h"

#include <cstdio>

namespace d1 { void log(const char*, ...) {} }  // (the program's)
static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x))))

int main() {
    const std::string xml =
        "<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name='Application Error'/>"
        "<EventID Qualifiers='0'>1000</EventID><TimeCreated SystemTime='2026-12-30T18:00:53.1Z'/></System><EventData>"
        "<Data>d1-native.exe</Data><Data Name='AppVersion'>0.0.0.0</Data><Data/><Data>nvoglv64.dll</Data></EventData></Event>";
    const auto d = d1::event_data(xml);
    CHECK(d.size() == 4 && d[0] == "d1-native.exe" && d[1] == "0.0.0.0" && d[2].empty() && d[3] == "nvoglv64.dll");
    CHECK(d1::event_attribute(xml, "Provider", "Name") == "Application Error");
    CHECK(d1::event_attribute(xml, "TimeCreated", "SystemTime") == "2026-12-30T18:00:53.1Z");
    CHECK(d1::event_attribute(xml, "Provider", "Guid").empty() && d1::event_attribute(xml, "Security", "UserID").empty());
    CHECK(d1::event_data("<Data").empty() && d1::event_data("<Data>x").empty() && d1::event_data("").empty());
    std::printf("last crash: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
