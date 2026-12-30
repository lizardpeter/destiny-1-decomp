// Windows' own record of crashes, out of its event log (last_crash.h).
#include "last_crash.h"

namespace d1 {

std::vector<std::string> event_data(const std::string& xml) {
    std::vector<std::string> out;
    for (size_t at = 0; (at = xml.find("<Data", at)) != std::string::npos;) {
        const size_t open = xml.find('>', at);
        if (open == std::string::npos) break;
        if (xml[open - 1] == '/') {
            out.emplace_back(), at = open;
            continue;
        }
        const size_t close = xml.find("</Data>", open);
        if (close == std::string::npos) break;
        out.push_back(xml.substr(open + 1, close - open - 1)), at = close;
    }
    return out;
}

std::string event_attribute(const std::string& xml, const std::string& element, const std::string& attribute) {
    const size_t at = xml.find("<" + element + " ");
    if (at == std::string::npos) return {};
    const size_t end = xml.find('>', at), name = xml.find(attribute + "=", at);
    if (name == std::string::npos || name > end) return {};
    const char quote = xml[name + attribute.size() + 1];
    const size_t from = name + attribute.size() + 2, to = xml.find(quote, from);
    return to == std::string::npos ? std::string() : xml.substr(from, to - from);
}

}  // namespace d1

#ifndef _WIN32
void d1::log_last_crashes() {}
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winevt.h>

#include <algorithm>
#include <thread>

namespace d1 {
void log(const char* fmt, ...);
namespace {
std::string narrow(const wchar_t* s) {
    std::string out(size_t(std::max(1, WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr))), 0);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), int(out.size()), nullptr, nullptr);
    out.pop_back();
    return out;
}

// The newest events of a channel, each as XML, until `see` has had enough (false).
template <class F>
void newest(const wchar_t* channel, const wchar_t* query, F&& see) {
    const EVT_HANDLE found = EvtQuery(nullptr, channel, query, EvtQueryChannelPath | EvtQueryReverseDirection);
    if (!found) return;
    EVT_HANDLE event;
    DWORD n;
    std::wstring text(16384, 0);
    for (bool more = true; more && EvtNext(found, 1, &event, 1000, 0, &n) && n;) {
        DWORD used = 0, values = 0;
        const DWORD size = DWORD((text.size() - 1) * sizeof(wchar_t));
        if (EvtRender(nullptr, event, EvtRenderEventXml, size, text.data(), &used, &values)) more = see(narrow(text.c_str()));
        EvtClose(event);
    }
    EvtClose(found);
}
}  // namespace

void log_last_crashes() {
    std::thread([] {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
        const std::wstring whole = path;
        const std::string exe = narrow(whole.substr(whole.find_last_of(L'\\') + 1).c_str());
        // (three days, in ms)
        int told = 0;
        newest(L"Application",
               L"*[System[(Provider[@Name='Application Error'] or Provider[@Name='Application Hang']) and TimeCreated[timediff(@SystemTime) <= 259200000]]]",
               [&](const std::string& xml) {
                   const std::vector<std::string> d = event_data(xml);
                   if (d.empty() || _stricmp(d[0].c_str(), exe.c_str()) != 0) return true;
                   const std::string when = event_attribute(xml, "TimeCreated", "SystemTime");
                   if (event_attribute(xml, "Provider", "Name") == "Application Hang") log("an earlier run, %s UTC: Windows ended it because it hung", when.c_str());
                   else if (d.size() >= 8)  // (name, version, time stamp, module, its version, its time stamp, code, offset)
                       log("an earlier run, %s UTC: it crashed in %s (%s) at offset 0x%s, code 0x%s", when.c_str(), d[3].c_str(), d[4].c_str(), d[7].c_str(), d[6].c_str());
                   return ++told < 5;
               });
        told = 0;
        newest(L"System",
               L"*[System[(Provider[@Name='Display'] or Provider[@Name='nvlddmkm'] or Provider[@Name='amdwddmg'] or Provider[@Name='igfx']) and TimeCreated[timediff(@SystemTime) <= 259200000]]]",
               [&](const std::string& xml) {
                   std::string what;
                   for (const std::string& s : event_data(xml)) what += (what.empty() ? "" : " | ") + s;
                   log("the graphics driver, %s UTC: %s", event_attribute(xml, "TimeCreated", "SystemTime").c_str(), what.substr(0, 300).c_str());
                   return ++told < 5;
               });
    }).detach();
}

}  // namespace d1
#endif
