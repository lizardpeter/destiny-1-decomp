// Destiny's trophies by number: the pack's icons are in the same order (sce_sys/trophy/trophy00.trp, TROP000.PNG ...);
// its texts are encrypted, so the English names are here. 0-41 the game, 42-51 The Taken King, 52-60 Rise of Iron.
#pragma once
#include <iterator>

namespace d1 {
struct Trophy {
    const char* name;
    char grade;  // b(ronze) s(ilver) g(old) p(latinum)
};
constexpr Trophy kTrophies[] = {
    {"Guardian Lord", 'p'}, {"Change of Heart", 'b'}, {"Ship Rite", 'b'}, {"Bane of the Emperor", 'b'}, {"Decryptologist", 'b'},
    {"Use of Weapons", 'b'}, {"The Life Exotic", 's'}, {"A New Steed", 'b'}, {"Suited for War", 's'}, {"Bane of the Kell", 'b'},
    {"Lucky 7s", 'b'}, {"Bane of the Dead", 'b'}, {"Inspector", 'b'}, {"Blink of an Eye", 'b'}, {"Valorous", 's'},
    {"Notorious", 's'}, {"Public Defender", 'b'}, {"Finders Keepers", 'b'}, {"Relic Hunter", 'b'}, {"Hunter Killer", 'b'},
    {"Giant Slayer", 'b'}, {"Witch Hunt", 'b'}, {"Ask Questions Later", 'b'}, {"Excessive Force", 'b'}, {"Triple Play", 's'},
    {"Raider", 's'}, {"Raiding Party", 's'}, {"Epic Raider", 'g'}, {"Flawless Raider", 'g'}, {"Vanguard Honor", 'b'},
    {"A Friend Indeed", 'b'}, {"Rising Vanguard", 'b'}, {"Strength of the Pack", 's'}, {"Flawless Striker", 'b'}, {"Ghost Hunter", 'b'},
    {"Dragon Slayer", 'b'}, {"Hunter Mastery", 's'}, {"Titan Mastery", 's'}, {"Warlock Mastery", 's'}, {"Packing Heat", 's'},
    {"Fully Weaponized", 's'}, {"Bane of the Machines", 'b'},
    {"The Taken King", 's'}, {"Night Court", 'b'}, {"Hunger Pangs", 'b'}, {"Second Wind", 'b'}, {"Stormcaller", 'b'},
    {"Sunbreaker", 'b'}, {"Nightstalker", 'b'}, {"Still Got Wolf Problems", 'b'}, {"The King is Dead", 'b'}, {"Long Live the King", 's'},
    {"Mountain Climber", 'b'}, {"The Young Wolf", 's'}, {"Student of History", 's'}, {"Sing the Iron Song", 'b'}, {"Supremacy", 'b'},
    {"Eye for an Eye", 'b'}, {"Forging Ahead", 'b'}, {"Spliced", 'b'}, {"Splicer God", 's'},
};
constexpr int kTrophyCount = int(std::size(kTrophies));
constexpr int kPlatinum = 0, kPlatinumNeeds = 41;  // the platinum comes with 1..41
static_assert(kTrophyCount == 61);
}  // namespace d1
