#pragma once
#include <shared_mutex>

namespace d1::ng {
// The engine's resources as its threads see them: held for change while an engine event replaces, moves or releases
// one (its object's fields and its native resource change together), for reading by a setter that takes one.
class ResourceGate {
    std::shared_mutex gate_;
public:
    auto read() { return std::shared_lock(gate_); }
    auto change() { return std::unique_lock(gate_); }
};
inline ResourceGate& resource_gate() {
    static auto* gate = new ResourceGate;  // (process lifetime, including late command-list teardown)
    return *gate;
}
}  // namespace d1::ng
