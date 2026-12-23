#pragma once
// Windows refuses to open, delete or replace a file while another program has it open without sharing that. Virus scanners,
// the search index and cloud folders (OneDrive) do so for some milliseconds, most of all with a file just written. So what is
// refused for that reason is tried again, for a third of a second at most. Elsewhere nothing is ever refused for it.
#include <chrono>
#include <system_error>
#include <thread>

namespace d1 {

// f: does it, leaving why it failed in ec; its last result is the answer.
template <class F>
auto patiently(std::error_code& ec, F&& f) {
    auto result = f(ec);
#if defined(_WIN32)
    using namespace std::chrono_literals;
    // (5 access denied, which a file being deleted answers too; 32 sharing violation; 33 lock violation. The C runtime makes
    // the first two one errno.)
    const auto held = [&] {
        return ec.category() == std::system_category() ? ec.value() == 5 || ec.value() == 32 || ec.value() == 33
                                                       : ec == std::errc::permission_denied;
    };
    for (auto pause = 5ms; held() && pause < 320ms; pause *= 2) {
        std::this_thread::sleep_for(pause);
        ec.clear();
        result = f(ec);
    }
#endif
    return result;
}

}  // namespace d1
