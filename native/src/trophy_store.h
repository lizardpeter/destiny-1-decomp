// The file of earned trophies: "<number> <seconds since 1970> <name>" a line; the name is for whoever reads the file.
// Written whole to a second file that then takes its place, so it is never half there.
#pragma once
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>

#include "patient_file.h"
#include "trophy_list.h"

namespace d1 {
class TrophyStore {
public:
    enum class Result { kNew, kHad, kNone };

    // The file's trophies. False: it is there but can't be read, and is then left as it is (nothing is saved).
    bool load(const std::filesystem::path& file) {
        path_ = file, earned_ = {}, broken_ = false;
        std::error_code e;
        if (!std::filesystem::exists(file, e) && !e) return true;
        std::FILE* const f = patiently(e, [&](std::error_code& why) { return opened(file, false, why); });
        if (!f) return !(broken_ = true);
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            int number = -1;
            long long when = 0;
            if (std::sscanf(line, "%d %lld", &number, &when) == 2 && number >= 0 && number < kTrophyCount) earned_[number] = when > 0 ? when : 1;
        }
        broken_ = std::ferror(f);
        std::fclose(f);
        return !broken_;
    }
    bool earned(int trophy) const { return trophy >= 0 && trophy < kTrophyCount && earned_[trophy]; }
    int count() const {
        int n = 0;
        for (int64_t t : earned_) n += t != 0;
        return n;
    }
    // platinum: this one completed it, and it is earned with it.
    Result earn(int trophy, int64_t now, bool& platinum) {
        platinum = false;
        if (trophy < 0 || trophy >= kTrophyCount) return Result::kNone;
        if (earned_[trophy]) return Result::kHad;
        earned_[trophy] = now;
        if (!earned_[kPlatinum]) {
            platinum = true;
            for (int i = 1; i <= kPlatinumNeeds; ++i) platinum &= earned_[i] != 0;
            if (platinum) earned_[kPlatinum] = now;
        }
        return Result::kNew;
    }
    bool save() const {
        if (broken_) return false;
        std::error_code e;
        std::filesystem::create_directories(path_.parent_path(), e);
        std::filesystem::path next = path_;
        next += ".new";
        std::FILE* const f = patiently(e, [&](std::error_code& why) { return opened(next, true, why); });
        if (!f) return false;
        for (int i = 0; i < kTrophyCount; ++i)
            if (earned_[i]) std::fprintf(f, "%d %lld %s\n", i, static_cast<long long>(earned_[i]), kTrophies[i].name);
        const bool written = !std::ferror(f) && flush(f);
        if (std::fclose(f) != 0 || !written) return std::filesystem::remove(next, e), false;
        patiently(e, [&](std::error_code& why) { return std::filesystem::rename(next, path_, why), 0; });
        if (!e) return true;
        return std::filesystem::remove(next, e), false;
    }

private:
    static std::FILE* open(const std::filesystem::path& p, bool write);
    static std::FILE* opened(const std::filesystem::path& p, bool write, std::error_code& why) {
        std::FILE* const f = open(p, write);
        why = f ? std::error_code() : std::error_code(errno, std::generic_category());
        return f;
    }
    static bool flush(std::FILE* f);  // to the disk
    std::filesystem::path path_;
    std::array<int64_t, kTrophyCount> earned_{};  // when, 0: not yet
    bool broken_ = false;
};
}  // namespace d1

#if defined(_WIN32)
#include <io.h>
inline std::FILE* d1::TrophyStore::open(const std::filesystem::path& p, bool write) { return _wfopen(p.c_str(), write ? L"wb" : L"rb"); }
inline bool d1::TrophyStore::flush(std::FILE* f) { return std::fflush(f) == 0 && _commit(_fileno(f)) == 0; }
#else
#include <unistd.h>
inline std::FILE* d1::TrophyStore::open(const std::filesystem::path& p, bool write) { return std::fopen(p.c_str(), write ? "wb" : "rb"); }
inline bool d1::TrophyStore::flush(std::FILE* f) { return std::fflush(f) == 0 && fsync(fileno(f)) == 0; }
#endif
