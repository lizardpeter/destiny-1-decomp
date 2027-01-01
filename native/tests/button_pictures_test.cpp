// The buttons' pictures as keys (button_pictures.cpp, P0241): which contents a tag is given with the keyboard and with a
// controller in use, when the player goes from one to the other, and the layout they are written in.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include "button_pictures.h"
#include "device_lists.h"
#include "engine/tag/tag_object.h"
#include "host_memory.h"
#include "os.h"
#include "pc_frontend.h"

namespace {
int failed;
#define CHECK(x) do { if (!(x)) std::printf("line %d: %s\n", __LINE__, #x), ++failed; } while (0)

bool g_keyboard;
struct Bound { uint32_t handle; uint64_t address; };
std::vector<Bound> g_bound;
}  // namespace

namespace d1 {
void native_texture_bound(void*, uint32_t handle, uint64_t address, bool) { g_bound.push_back({handle, address}); }
void* native_memory_alloc(uint64_t size, uint64_t, const char*) { return std::calloc(1, size); }
namespace render {
bool keyboard_prompts() { return g_keyboard; }
int prompt_label(uint32_t glyph, char16_t* out, int) { return out[0] = char16_t(glyph == 0xE002 ? 'E' : 'Q'), out[1] = 0, 1; }
}  // namespace render
namespace os {  // (a letter as a block: its left half)
TextPicture text_picture(const std::string& s, int pixels, bool) {
    TextPicture t{int(s.size()) * pixels / 2, pixels, {}};
    t.coverage.assign(size_t(t.w * t.h), 255);
    return t;
}
}  // namespace os
}  // namespace d1

// A texture's header as the engine has it (read by textures.cpp's read_texture_asset).
static void header(uint8_t* object, uint32_t format, uint32_t size, uint32_t pitch) {
    const uint32_t w[5] = {0, format << 20, (size - 1) | (size - 1) << 14, 13u << 20, (pitch - 1) << 13};
    std::memcpy(object, w, sizeof w);
}

// The engine's tag table with one block of 64-byte objects, where the executable has its address.
static bool tags(uint32_t block_of, uint8_t* objects) {
    constexpr uint64_t at = d1::kImageBase + 0x01a238a0, page = at & ~uint64_t(0xFFFF);
#ifdef _WIN32
    if (!VirtualAlloc(reinterpret_cast<void*>(page), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return false;
#else
    if (mmap(reinterpret_cast<void*>(page), 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return false;
#endif
    static std::vector<uint8_t> table(0x4000 * 0x40);
    static uint8_t* address = table.data();
    const int32_t hi = int32_t(block_of) >> 13, size = 64;
    uint8_t* const block = table.data() + uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) * 0x40;
    std::memcpy(block + 0x10, &objects, 8), std::memcpy(block + 0x30, &size, 4);
    *reinterpret_cast<uint8_t***>(at) = &address;
    return true;
}

int main() {
    using namespace d1;
    constexpr uint32_t square = 0x80aa22d3, other = 0x80aa22d6;
    static uint8_t objects[0x400 * 64];
    if (!tags(square, objects)) return std::puts("the executable's address is taken"), 1;
    uint8_t* const object = engine::tag_object(square);
    header(object, 10, 42, 48);
    std::vector<uint8_t> package(48 * 48 * 4, 0x5A);
    const uint64_t address = uint64_t(package.data());

    // another texture, and nothing: as they are
    header(engine::tag_object(other), 10, 42, 48);
    CHECK(button_pictures::bound(other, address) == address);
    CHECK(button_pictures::bound(square, 0) == 0);
    // not what the table takes it for: as it is
    header(object, 10, 64, 64);
    CHECK(button_pictures::bound(square, address) == address);
    header(object, 10, 42, 48);

    // a controller: the package's own bytes
    const uint64_t own = button_pictures::bound(square, address);
    CHECK(own && !std::memcmp(reinterpret_cast<const void*>(own), package.data(), package.size()));
    button_pictures::frame();
    CHECK(g_bound.empty());

    // the keyboard is used: the loaded picture is filled again, with a key
    g_keyboard = true;
    button_pictures::frame();
    button_pictures::frame();
    CHECK(g_bound.size() == 1 && g_bound[0].handle == square && g_bound[0].address != own);
    const auto* key = reinterpret_cast<const uint8_t*>(g_bound.at(0).address);
    const auto alpha = [&](int x, int y) {
        int in = 0;
        for (int b = 0; b < 3; ++b) in |= (x >> b & 1) << (2 * b) | (y >> b & 1) << (2 * b + 1);
        return key[((y / 8 * 6 + x / 8) * 64 + in) * 4 + 3];
    };
    CHECK(alpha(0, 0) == 0 && alpha(41, 41) == 0);                          // outside the corners
    CHECK(alpha(3, 21) == 255 && alpha(38, 21) == 255 && alpha(21, 3) == 255);  // the key
    CHECK(alpha(21, 21) == 0);                                              // the letter, cut out

    // loaded while the keyboard is in use: the key at once; and back to the controller's
    CHECK(button_pictures::bound(square, address) == uint64_t(key));
    g_keyboard = false;
    button_pictures::frame();
    CHECK(g_bound.size() == 2 && !std::memcmp(reinterpret_cast<const void*>(g_bound[1].address), package.data(), package.size()));
    // gone: nothing to fill
    button_pictures::released(square);
    g_keyboard = true;
    button_pictures::frame();
    CHECK(g_bound.size() == 2);
    std::printf(failed ? "%d failed\n" : "button pictures: passed\n", failed);
    return failed != 0;
}
