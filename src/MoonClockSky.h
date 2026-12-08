#pragma once

#include <Arduino.h>

// Northern-hemisphere constellations by season, placed on the 386x386 round display
// (generated from star RA/Dec, projected per constellation). brightness: 0 dim, 1 normal, 2 bright.
struct SkyStar { int16_t x; int16_t y; uint8_t brightness; };
struct SkyLine { uint8_t a; uint8_t b; };
struct SkyConstellation { const SkyStar* stars; uint8_t starCount; const SkyLine* lines; uint8_t lineCount; };

constexpr SkyStar kSkySpringUrsaMajorStars[] = {{149, 34, 2}, {150, 54, 1}, {123, 64, 1}, {112, 52, 0}, {92, 55, 2}, {76, 59, 1}, {64, 80, 1}};
constexpr SkyLine kSkySpringUrsaMajorLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {3, 4}, {4, 5}, {5, 6}};
constexpr SkyStar kSkySpringLeoStars[] = {{334, 118, 2}, {334, 110, 0}, {329, 105, 1}, {330, 98, 0}, {340, 94, 0}, {343, 98, 0}, {307, 103, 1}, {293, 114, 2}, {307, 112, 0}};
constexpr SkyLine kSkySpringLeoLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {2, 6}, {6, 7}, {7, 8}, {8, 0}, {6, 8}};
constexpr SkyStar kSkySpringVirgoStars[] = {{24, 229, 2}, {55, 202, 1}, {40, 167, 1}, {91, 193, 0}, {17, 199, 0}};
constexpr SkyLine kSkySpringVirgoLines[] = {{3, 1}, {1, 2}, {1, 0}, {1, 4}, {4, 0}};
constexpr SkyStar kSkySpringBootesStars[] = {{337, 195, 2}, {302, 152, 1}, {282, 79, 0}, {317, 91, 0}, {318, 134, 0}, {362, 199, 0}};
constexpr SkyLine kSkySpringBootesLines[] = {{0, 5}, {0, 4}, {4, 3}, {3, 2}, {2, 1}, {1, 4}};
constexpr SkyConstellation kSpringConstellations[] = {
  {kSkySpringUrsaMajorStars, sizeof(kSkySpringUrsaMajorStars) / sizeof(SkyStar), kSkySpringUrsaMajorLines, sizeof(kSkySpringUrsaMajorLines) / sizeof(SkyLine)},
  {kSkySpringLeoStars, sizeof(kSkySpringLeoStars) / sizeof(SkyStar), kSkySpringLeoLines, sizeof(kSkySpringLeoLines) / sizeof(SkyLine)},
  {kSkySpringVirgoStars, sizeof(kSkySpringVirgoStars) / sizeof(SkyStar), kSkySpringVirgoLines, sizeof(kSkySpringVirgoLines) / sizeof(SkyLine)},
  {kSkySpringBootesStars, sizeof(kSkySpringBootesStars) / sizeof(SkyStar), kSkySpringBootesLines, sizeof(kSkySpringBootesLines) / sizeof(SkyLine)},
};
constexpr int kSpringConstellationCount = 4;

constexpr SkyStar kSkySummerLyraStars[] = {{136, 36, 2}, {124, 29, 0}, {123, 46, 0}, {114, 81, 1}, {100, 87, 1}};
constexpr SkyLine kSkySummerLyraLines[] = {{0, 1}, {0, 2}, {1, 2}, {2, 3}, {3, 4}, {4, 2}};
constexpr SkyStar kSkySummerCygnusStars[] = {{294, 76, 2}, {305, 91, 1}, {335, 128, 1}, {291, 110, 1}, {327, 77, 0}};
constexpr SkyLine kSkySummerCygnusLines[] = {{0, 1}, {1, 2}, {4, 1}, {1, 3}};
constexpr SkyStar kSkySummerAquilaStars[] = {{307, 172, 2}, {312, 164, 1}, {301, 185, 0}, {338, 201, 0}, {362, 148, 0}, {282, 220, 0}};
constexpr SkyLine kSkySummerAquilaLines[] = {{1, 0}, {0, 2}, {0, 3}, {3, 4}, {2, 5}};
constexpr SkyStar kSkySummerScorpiusStars[] = {{88, 92, 0}, {92, 102, 1}, {93, 113, 0}, {77, 111, 0}, {71, 114, 2}, {66, 120, 0}, {56, 140, 1}, {55, 152, 0}, {19, 156, 1}, {28, 150, 0}, {26, 149, 1}};
constexpr SkyLine kSkySummerScorpiusLines[] = {{0, 1}, {1, 2}, {1, 3}, {3, 4}, {4, 5}, {5, 6}, {6, 7}, {7, 8}, {8, 10}, {10, 9}};
constexpr SkyConstellation kSummerConstellations[] = {
  {kSkySummerLyraStars, sizeof(kSkySummerLyraStars) / sizeof(SkyStar), kSkySummerLyraLines, sizeof(kSkySummerLyraLines) / sizeof(SkyLine)},
  {kSkySummerCygnusStars, sizeof(kSkySummerCygnusStars) / sizeof(SkyStar), kSkySummerCygnusLines, sizeof(kSkySummerCygnusLines) / sizeof(SkyLine)},
  {kSkySummerAquilaStars, sizeof(kSkySummerAquilaStars) / sizeof(SkyStar), kSkySummerAquilaLines, sizeof(kSkySummerAquilaLines) / sizeof(SkyLine)},
  {kSkySummerScorpiusStars, sizeof(kSkySummerScorpiusStars) / sizeof(SkyStar), kSkySummerScorpiusLines, sizeof(kSkySummerScorpiusLines) / sizeof(SkyLine)},
};
constexpr int kSummerConstellationCount = 4;

constexpr SkyStar kSkyAutumnPegasusStars[] = {{89, 125, 1}, {89, 91, 1}, {47, 125, 0}, {50, 89, 2}};
constexpr SkyLine kSkyAutumnPegasusLines[] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
constexpr SkyStar kSkyAutumnCassiopeiaStars[] = {{321, 78, 1}, {296, 95, 2}, {283, 68, 1}, {260, 71, 1}, {237, 49, 0}};
constexpr SkyLine kSkyAutumnCassiopeiaLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}};
constexpr SkyStar kSkyAutumnAndromedaStars[] = {{350, 124, 2}, {329, 118, 0}, {308, 102, 1}, {270, 80, 1}};
constexpr SkyLine kSkyAutumnAndromedaLines[] = {{0, 1}, {1, 2}, {2, 3}};
constexpr SkyStar kSkyAutumnPerseusStars[] = {{99, 89, 0}, {85, 103, 0}, {66, 123, 2}, {48, 135, 0}, {33, 179, 0}, {37, 225, 0}, {82, 173, 1}};
constexpr SkyLine kSkyAutumnPerseusLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {2, 6}};
constexpr SkyStar kSkyAutumnFomalhautStars[] = {{40, 270, 2}};
constexpr SkyConstellation kAutumnConstellations[] = {
  {kSkyAutumnPegasusStars, sizeof(kSkyAutumnPegasusStars) / sizeof(SkyStar), kSkyAutumnPegasusLines, sizeof(kSkyAutumnPegasusLines) / sizeof(SkyLine)},
  {kSkyAutumnCassiopeiaStars, sizeof(kSkyAutumnCassiopeiaStars) / sizeof(SkyStar), kSkyAutumnCassiopeiaLines, sizeof(kSkyAutumnCassiopeiaLines) / sizeof(SkyLine)},
  {kSkyAutumnAndromedaStars, sizeof(kSkyAutumnAndromedaStars) / sizeof(SkyStar), kSkyAutumnAndromedaLines, sizeof(kSkyAutumnAndromedaLines) / sizeof(SkyLine)},
  {kSkyAutumnPerseusStars, sizeof(kSkyAutumnPerseusStars) / sizeof(SkyStar), kSkyAutumnPerseusLines, sizeof(kSkyAutumnPerseusLines) / sizeof(SkyLine)},
  {kSkyAutumnFomalhautStars, sizeof(kSkyAutumnFomalhautStars) / sizeof(SkyStar), nullptr, 0},
};
constexpr int kAutumnConstellationCount = 5;

constexpr SkyStar kSkyWinterOrionStars[] = {{66, 98, 0}, {33, 115, 2}, {82, 122, 1}, {71, 165, 1}, {64, 171, 1}, {56, 175, 1}, {45, 226, 1}, {99, 216, 2}};
constexpr SkyLine kSkyWinterOrionLines[] = {{0, 1}, {0, 2}, {1, 5}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {3, 7}};
constexpr SkyStar kSkyWinterTaurusStars[] = {{336, 200, 2}, {341, 193, 0}, {347, 203, 0}, {345, 198, 0}, {341, 202, 0}, {297, 188, 1}, {304, 167, 1}, {367, 180, 1}, {369, 179, 0}, {368, 180, 0}, {366, 179, 0}, {369, 180, 0}, {367, 180, 0}};
constexpr SkyLine kSkyWinterTaurusLines[] = {{2, 3}, {3, 1}, {2, 0}, {0, 4}, {0, 5}, {1, 6}, {7, 8}, {7, 10}, {9, 11}};
constexpr SkyStar kSkyWinterPerseusStars[] = {{312, 188, 0}, {307, 193, 0}, {299, 202, 2}, {292, 206, 0}, {286, 224, 0}, {287, 242, 0}, {305, 222, 1}};
constexpr SkyLine kSkyWinterPerseusLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {2, 6}};
constexpr SkyStar kSkyWinterGeminiStars[] = {{66, 70, 2}, {61, 78, 2}, {92, 85, 0}, {103, 91, 0}, {107, 91, 0}, {74, 92, 0}, {82, 95, 0}, {95, 104, 1}};
constexpr SkyLine kSkyWinterGeminiLines[] = {{0, 2}, {2, 3}, {3, 4}, {1, 5}, {5, 6}, {6, 7}, {0, 1}};
constexpr SkyStar kSkyWinterAurigaStars[] = {{291, 45, 2}, {265, 48, 1}, {265, 72, 0}, {285, 99, 1}, {303, 85, 0}};
constexpr SkyLine kSkyWinterAurigaLines[] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 0}};
constexpr SkyStar kSkyWinterCanisMajorStars[] = {{74, 229, 2}, {95, 234, 1}, {53, 268, 1}, {62, 278, 1}, {39, 280, 0}, {97, 283, 0}};
constexpr SkyLine kSkyWinterCanisMajorLines[] = {{0, 1}, {0, 2}, {2, 3}, {2, 4}, {1, 5}, {5, 3}};
constexpr SkyStar kSkyWinterCanisMinorStars[] = {{289, 292, 2}, {331, 250, 1}};
constexpr SkyLine kSkyWinterCanisMinorLines[] = {{0, 1}};
constexpr SkyConstellation kWinterConstellations[] = {
  {kSkyWinterOrionStars, sizeof(kSkyWinterOrionStars) / sizeof(SkyStar), kSkyWinterOrionLines, sizeof(kSkyWinterOrionLines) / sizeof(SkyLine)},
  {kSkyWinterTaurusStars, sizeof(kSkyWinterTaurusStars) / sizeof(SkyStar), kSkyWinterTaurusLines, sizeof(kSkyWinterTaurusLines) / sizeof(SkyLine)},
  {kSkyWinterPerseusStars, sizeof(kSkyWinterPerseusStars) / sizeof(SkyStar), kSkyWinterPerseusLines, sizeof(kSkyWinterPerseusLines) / sizeof(SkyLine)},
  {kSkyWinterGeminiStars, sizeof(kSkyWinterGeminiStars) / sizeof(SkyStar), kSkyWinterGeminiLines, sizeof(kSkyWinterGeminiLines) / sizeof(SkyLine)},
  {kSkyWinterAurigaStars, sizeof(kSkyWinterAurigaStars) / sizeof(SkyStar), kSkyWinterAurigaLines, sizeof(kSkyWinterAurigaLines) / sizeof(SkyLine)},
  {kSkyWinterCanisMajorStars, sizeof(kSkyWinterCanisMajorStars) / sizeof(SkyStar), kSkyWinterCanisMajorLines, sizeof(kSkyWinterCanisMajorLines) / sizeof(SkyLine)},
  {kSkyWinterCanisMinorStars, sizeof(kSkyWinterCanisMinorStars) / sizeof(SkyStar), kSkyWinterCanisMinorLines, sizeof(kSkyWinterCanisMinorLines) / sizeof(SkyLine)},
};
constexpr int kWinterConstellationCount = 7;

