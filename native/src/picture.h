// Small pictures for notices: 8-bit RGBA, and a reader for the PNG files in the game's folder (deflate, 8 bits a
// channel, RGB or RGBA, not interlaced). A file that isn't that, or is damaged, gives no picture.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

namespace d1 {
struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
    uint8_t* at(uint32_t x, uint32_t y) { return &rgba[(size_t(y) * w + x) * 4]; }
    const uint8_t* at(uint32_t x, uint32_t y) const { return &rgba[(size_t(y) * w + x) * 4]; }
};

namespace png {
// RFC 1951. False: damaged, or it doesn't end with exactly `size` bytes.
class Inflate {
public:
    static bool run(const uint8_t* in, size_t n, std::vector<uint8_t>& out, size_t size) {
        Inflate i{in, n, out, size};
        out.reserve(size);
        bool last = false;
        while (!last) {
            last = i.bits(1);
            const uint32_t kind = i.bits(2);
            if (i.bad_ || !(kind == 0 ? i.stored() : kind == 1 ? i.fixed() : kind == 2 && i.dynamic())) return false;
        }
        return !i.bad_ && out.size() == size;
    }

private:
    struct Codes {
        uint16_t count[16] = {}, symbol[288] = {};
        void set(const uint8_t* lengths, int n) {
            std::fill_n(count, 16, uint16_t(0));
            for (int i = 0; i < n; ++i) ++count[lengths[i]];
            count[0] = 0;
            uint16_t at[16] = {};
            for (int l = 1; l < 15; ++l) at[l + 1] = uint16_t(at[l] + count[l]);
            for (int i = 0; i < n; ++i)
                if (lengths[i]) symbol[at[lengths[i]]++] = uint16_t(i);
        }
    };
    Inflate(const uint8_t* in, size_t n, std::vector<uint8_t>& out, size_t size) : in_(in), n_(n), out_(out), size_(size) {}
    uint32_t bits(int n) {
        while (have_ < n) {
            if (at_ >= n_) return bad_ = true, 0;
            buffer_ |= uint32_t(in_[at_++]) << have_;
            have_ += 8;
        }
        const uint32_t v = buffer_ & ((1u << n) - 1);
        buffer_ >>= n, have_ -= n;
        return v;
    }
    int code(const Codes& c) {
        int value = 0, first = 0, index = 0;
        for (int l = 1; l <= 15; ++l) {
            value |= int(bits(1));
            if (bad_) return -1;
            if (value - c.count[l] < first) return c.symbol[index + value - first];
            index += c.count[l], first = (first + c.count[l]) << 1, value <<= 1;
        }
        return -1;
    }
    bool stored() {
        buffer_ = 0, have_ = 0;
        if (n_ - at_ < 4) return false;
        const uint32_t n = in_[at_] | in_[at_ + 1] << 8, check = in_[at_ + 2] | in_[at_ + 3] << 8;
        at_ += 4;
        if (n != (~check & 0xffff) || n > n_ - at_ || n > size_ - out_.size()) return false;
        out_.insert(out_.end(), in_ + at_, in_ + at_ + n);
        at_ += n;
        return true;
    }
    bool fixed() {
        uint8_t l[288 + 30];
        for (int i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::fill_n(l + 288, 30, uint8_t(5));
        literals_.set(l, 288), distances_.set(l + 288, 30);
        return codes();
    }
    bool dynamic() {
        const int literals = int(bits(5)) + 257, distances = int(bits(5)) + 1, lengths = int(bits(4)) + 4;
        if (bad_ || literals > 286 || distances > 30) return false;
        static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        uint8_t l[320] = {};
        for (int i = 0; i < lengths; ++i) l[kOrder[i]] = uint8_t(bits(3));
        literals_.set(l, 19);
        std::fill_n(l, 19, uint8_t(0));
        for (int i = 0; i < literals + distances;) {
            const int s = code(literals_);
            if (s < 0) return false;
            if (s < 16) {
                l[i++] = uint8_t(s);
                continue;
            }
            if (s == 16 && i == 0) return false;
            const uint8_t v = s == 16 ? l[i - 1] : 0;
            int n = s == 16 ? 3 + int(bits(2)) : s == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
            if (i + n > literals + distances) return false;
            while (n--) l[i++] = v;
        }
        literals_.set(l, literals), distances_.set(l + literals, distances);
        return !bad_ && codes();
    }
    bool codes() {
        static constexpr uint16_t kLength[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t kDistance[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                   193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        for (;;) {
            const int s = code(literals_);
            if (s < 0) return false;
            if (s == 256) return true;
            if (s < 256) {
                if (out_.size() >= size_) return false;
                out_.push_back(uint8_t(s));
                continue;
            }
            if (s > 285) return false;
            size_t n = kLength[s - 257] + bits(kLengthBits[s - 257]);
            const int d = code(distances_);
            if (d < 0 || d > 29) return false;
            const size_t back = kDistance[d] + bits(d < 2 ? 0 : d / 2 - 1);
            if (bad_ || back > out_.size() || n > size_ - out_.size()) return false;
            while (n--) out_.push_back(out_[out_.size() - back]);
        }
    }
    const uint8_t* in_;
    size_t n_, at_ = 0;
    std::vector<uint8_t>& out_;
    size_t size_;
    uint32_t buffer_ = 0;
    int have_ = 0;
    bool bad_ = false;
    Codes literals_, distances_;
};

inline uint32_t big(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

inline std::optional<Picture> read(const uint8_t* d, size_t n) {
    static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (n < 8 || std::memcmp(d, kSignature, 8) != 0) return {};
    Picture p;
    uint32_t channels = 0;
    std::vector<uint8_t> packed;
    for (size_t at = 8; n - at >= 12;) {
        const uint32_t size = big(d + at);
        const uint8_t* const type = d + at + 4;
        const uint8_t* const data = type + 4;
        if (size > n - at - 12) return {};
        if (!std::memcmp(type, "IHDR", 4)) {
            if (size != 13) return {};
            p.w = big(data), p.h = big(data + 4);
            if (!p.w || !p.h || p.w > 4096 || p.h > 4096 || data[8] != 8 || (data[9] != 2 && data[9] != 6) || data[12]) return {};
            channels = data[9] == 6 ? 4 : 3;
        } else if (!std::memcmp(type, "IDAT", 4)) {
            packed.insert(packed.end(), data, data + size);
        } else if (!std::memcmp(type, "IEND", 4)) {
            break;
        }
        at += size_t(size) + 12;
    }
    if (!channels || packed.size() < 2) return {};
    const size_t row = size_t(p.w) * channels;
    std::vector<uint8_t> raw;
    if (!Inflate::run(packed.data() + 2, packed.size() - 2, raw, (row + 1) * p.h)) return {};
    p.rgba.resize(size_t(p.w) * p.h * 4);
    std::vector<uint8_t> above(row, 0);
    for (uint32_t y = 0; y < p.h; ++y) {
        uint8_t* const line = &raw[(row + 1) * y + 1];
        const uint8_t filter = line[-1];
        if (filter > 4) return {};
        for (size_t i = 0; i < row; ++i) {
            const int a = i >= channels ? line[i - channels] : 0, b = above[i], c = i >= channels ? above[i - channels] : 0;
            const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
            const int guess = filter == 0 ? 0 : filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            line[i] = uint8_t(line[i] + guess);
        }
        for (uint32_t x = 0; x < p.w; ++x) {
            uint8_t* const to = p.at(x, y);
            std::memcpy(to, line + size_t(x) * channels, channels);
            if (channels == 3) to[3] = 255;
        }
        std::memcpy(above.data(), line, row);
    }
    return p;
}
}  // namespace png
}  // namespace d1
