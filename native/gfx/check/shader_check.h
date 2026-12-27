// The check of recompiled shaders against their original GCN programs (shader_check.cpp;
// docs/native-shaders.md, "Checked against the original"), one program at a time: used by
// `d1-shadertool check` and by d1-native's first-launch shader preparation on the player's own GPU.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace d1::gcn::check {

struct Outcome {
    enum Kind { Match, Differ, NotChecked } kind = NotChecked;
    std::string why;                  // the first difference, or why it was not checked
    uint64_t compared = 0, sensitive = 0;  // pixels or vertices compared / left out (precision)
    bool skip = false;                // (left out by the caller's filter)
    bool lost = false;                // the GPU never finished it: the session is of no more use
};

// A Vulkan device of its own and the harness's resources.
class Session {
public:
    Session();
    ~Session();
    bool init(char* err, size_t n);
    std::string device() const;
    // code: the program (and a vertex program's fetch shader after it); hdr: the engine's shader object.
    Outcome run(const std::vector<uint8_t>& code, const std::vector<uint8_t>& hdr, bool vs, uint32_t seed, int seeds,
                bool branchy_only = false);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace d1::gcn::check
