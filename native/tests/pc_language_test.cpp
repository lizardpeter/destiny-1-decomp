// pc_language.h: package names, system languages and the choice between them.
#include "../src/pc_language.h"

#include <cstdio>

using namespace d1::pc_language;
static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))

int main() {
    CHECK(of_package("ps4_cinematic_queen_activi_0204_en_0.pkg") == 0);
    CHECK(of_package("ps4_x_0204_jpn_12.pkg") == 1);
    CHECK(of_package("ps4_x_0204_pt_1.pkg") == 10);
    CHECK(of_package("ps4_venus_destination_0402_0.pkg") == -1);
    CHECK(of_package("ps4_en_0402_0.pkg") == -1);
    CHECK(of_package("x_0204_en_0.pkg.part") == -1);
    CHECK(of_package("_en_0.pkg") == 0);
    CHECK(of_package("en_0.pkg") == -1);
    CHECK(of_package("_.pkg") == -1);
    CHECK(of_package(".pkg") == -1);
    CHECK(of_package("") == -1);
    for (int i = 0; i < kCount; ++i) CHECK(of_package("a_0001_" + std::string(kSuffixes[i]) + "_3.pkg") == i);

    CHECK(of_system("fr-FR").first == 3);
    CHECK(of_system("pt_BR.UTF-8").first == 10);
    CHECK(of_system("de").first == 2);
    CHECK(of_system("es").first == 4 && of_system("es-ES").first == 4 && of_system("es-MX").first == 5 && of_system("es-419").first == 5);
    CHECK(of_system("es-MX").second == 4);
    CHECK(of_system("zh-Hant-TW").first == 8 && of_system("zh-TW").first == 8 && of_system("zh-CN").first == 9);
    CHECK(of_system("C").first == -1 && of_system("").first == -1 && of_system("nl-NL").first == -1);
    CHECK(of_system("den").first == -1);

    const uint32_t en = 1, all = 0xfff;
    CHECK(choose("auto", "fr-FR", en) == 0);  // not installed: English, whatever the game's list of languages says
    CHECK(choose("auto", "fr-FR", en | 1 << 3) == 3);
    CHECK(choose("auto", "nl-NL", all) == 0);
    CHECK(choose("auto", "es-MX", en | 1 << 4) == 4);
    CHECK(choose("auto", "es-MX", all) == 5);
    CHECK(choose("french", "de-DE", all) == 3);
    CHECK(choose("fr", "de-DE", all) == 3);
    CHECK(choose("polish", "de-DE", en | 1 << 2) == 0);
    CHECK(choose("nonsense", "de-DE", all) == 0);
    CHECK(choose("", "de-DE", all) == 2);
    CHECK(choose("auto", "de-DE", 0) == 0);
    std::printf(g_failed ? "%d failed\n" : "pc language: all passed\n", g_failed);
    return g_failed != 0;
}
