// P0144: Wwise's audio frame of 256 samples (include/external_libraries/wwise/frame_size.h). Not here because they are something
// else's 1024: the resampler's pitch slide (00f13b20..00f16cd0, 21 ms however the frames are cut), the pitch shifter's window
// (00e83ff0, 01214cd0), Vorbis' windows (00f2e0f0), a filter bank's blocks (00f35980..00f35f40, up to 1024), ATRAC9 (00f1beb0) and the
// decoders' and busses' memory (00f2bdf0, 00ef9090), which stays larger than a frame needs. A time is turned into frames at
// four places: (ms + 20) / 21 there, exactly ms / 5.33 rounded up here (x/21 is x*(1 + 86186187h/2^32)/32; 3x/16 is x*(1 + 1/2)/8).
#include "external_libraries/wwise/frame_size.h"

#include <cstring>

#include "d1/image.h"
#include "external_libraries/wwise/audio_output.h"

namespace d1::wwise {
static_assert(kFrameSamples == 1024 && kPcFrameSamples == 256);

const FramePatch kFramePatches[] = {
    // the mixer
    {0x00ed070b, "c7433000040000", "c7433000010000", "an output's buffer"},
    {0x00ef7415, "66b90004", "66b90001", "a bus"},
    {0x00f030a7, "b900040000", "b900010000", "a bus"},
    {0x00ef84b0, "66b80004", "66b80001", "a voice's samples"},
    {0x00ef84bb, "66b80800", "66b80200", "a voice's samples, for a motion device"},
    {0x00ef90ad, "66c783480400000004", "66c783480400000001", "the output's mix"},
    {0x00ef90b6, "c7834c0400000000803a", "c7834c0400000000803b", "its share a sample"},
    {0x00ef9236, "66c783600400000004", "66c783600400000001", "the output's mix"},
    {0x00efb73a, "ba08000000be00040000", "ba02000000be00010000", "a voice that begins within a frame"},
    {0x00efc4f7, "ba08000000b800040000", "ba02000000b800010000", "a voice that is made ready"},
    {0x0121e440, "b800040000", "b800010000", "the most an effect is given"},
    {0x00f1bc98, "81f900040000", "81f900010000", "a source skipped in frames"},
    {0x00f1bcb0, "c745d800040000", "c745d800010000", "a source skipped in frames"},
    {0x00f1bcdc, "81f900040000", "81f900010000", "a source skipped in frames"},
    // times in frames
    {0x00ef3c26, "83c114b887611886", "83c105b800000080", "ms to frames: a fade that is changed"},
    {0x00ef3c4f, "c1e904", "c1e902", "ms to frames"},
    {0x00f12496, "83c014ba87611886", "83c005ba00000080", "ms to frames: a fade"},
    {0x00f124ae, "c1e804", "c1e802", "ms to frames"},
    {0x00f11038, "b887611886", "b800000080", "ms to frames: a sound's path"},
    {0x00f11052, "83c114", "83c105", "ms to frames"},
    {0x00f11065, "c1ea04", "c1ea02", "ms to frames"},
    {0x00f11068, "83f914", "83f905", "ms to frames: none is one"},
    {0x00f113d0, "bf87611886", "bf00000080", "ms to frames: a sound's path goes on"},
    {0x00f11456, "83c214", "83c205", "ms to frames"},
    {0x00f11469, "c1ee04", "c1ee02", "ms to frames"},
    {0x00f1146c, "83fa14", "83fa05", "ms to frames: none is one"},
    // samples in frames
    {0x00ebe07d, "c1eb0a", "c1eb08", "an action's delay"},
    {0x00ebe082, "c1e10a", "c1e108", "an action's delay"},
    {0x00ebe0b0, "c1e10a", "c1e108", "an action's delay"},
    {0x00e9d29c, "c1e916", "c1e918", "a music fade's start"},
    {0x00e9d2a1, "c1f90a", "c1f908", "a music fade's start"},
    {0x00e9d2a7, "81fa00fcffff", "81fa00ffffff", "a music fade's start"},
    {0x00e9e961, "c1ee16", "c1ee18", "a piece of music put on the nearest frame"},
    {0x00e9e966, "81e600fcffff", "81e600ffffff", "a piece of music put on the nearest frame"},
    {0x00e9e970, "81fa00020000", "81fa80000000", "a piece of music put on the nearest frame"},
    {0x00e9e97c, "be00040000", "be00010000", "a piece of music put on the nearest frame"},
    {0x00ea9ff2, "0500040000", "0500010000", "music's look ahead, up to whole frames"},
    {0x00ea9ffb, "05ff0300002500fcffff", "05ff0000002500ffffff", "music's look ahead, up to whole frames"},
    {0x00e98329, "be00040000", "be00010000", "the music goes on"},
    {0x00e983fe, "4881c300fcffff", "4881c300ffffff", "an event in this frame of music"},
    {0x00e99579, "4981c700fcffff", "4981c700ffffff", "an event in this frame of music"},
    {0x00f0d758, "c1e20a81c200280000", "c1e20881c200250000", "the least between two sounds of a sequence, its look ahead and 192 ms"},
    {0x00f0df5f, "b808000000bb00040000", "b802000000bb00010000", "the least between two sounds of a sequence"},
    {0x00f0e02b, "81fb00040000", "81fb00010000", "the least between two sounds of a sequence"},
    // the levels' fall, each frame exp(-0.0213 / release)
    {0x016b1b4c, "3ec3aebc", "3ec3aebb", "a bus's level falls"},
    {0x016b1b74, "3ec3aebc", "3ec3aebb", "a bus's level falls"},
};
const size_t kFramePatchCount = sizeof kFramePatches / sizeof *kFramePatches;

namespace {
size_t bytes_of(const char* hex, uint8_t* out) {
    const auto digit = [](char c) { return uint8_t(c <= '9' ? c - '0' : c - 'a' + 10); };
    size_t n = 0;
    for (; hex[2 * n]; ++n) out[n] = uint8_t(digit(hex[2 * n]) << 4 | digit(hex[2 * n + 1]));
    return n;
}
}  // namespace

bool install_frame_size() {
    uint8_t b[16];
    for (const FramePatch& p : kFramePatches)
        if (const size_t n = bytes_of(p.original, b); std::memcmp(&image_global<uint8_t>(p.va), b, n) != 0) return false;
    for (const FramePatch& p : kFramePatches) {
        const size_t n = bytes_of(p.now, b);
        std::memcpy(&image_global<uint8_t>(p.va), b, n);
    }
    return true;
}

void set_look_ahead() {
    uint32_t& frames = image_global<uint32_t>(0x018fb8ec);
    frames = (frames + 1) * (kFrameSamples / kPcFrameSamples) - 1;  // (it is used as that and one more)
}

}  // namespace d1::wwise
