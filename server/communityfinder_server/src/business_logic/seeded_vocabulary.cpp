#include "business_logic/seeded_vocabulary.h"

#include "db_schema/neighborhoods.h"
#include "db_schema/scene_tags.h"

namespace {

// GD1 §1 — the twelve locked by SUTP Q4a.
constexpr CategorySeed kCategorySeeds[] = {
    { "bar", "Bar & club nights" },
    { "drag", "Drag" },
    { "nightlife", "Nightlife" },
    { "music", "Music & concerts" },
    { "theatre", "Theatre & film" },
    { "arts", "Arts & culture" },
    { "pride", "Pride & festivals" },
    { "sports", "Sports & recreation" },
    { "outdoors", "Outdoors" },
    { "volunteer", "Volunteering" },
    { "protest", "Protest & civic" },
    { "community", "Community & social" },
};

// GD1 §2 — eleven tags; sapphic / trans / qtpoc are link-out scenes.
constexpr SceneTagSeed kSceneTagSeeds[] = {
    { "bear", "Bears", DbSchema::kSceneTagsCoverageFull },
    { "leather", "Leather & kink", DbSchema::kSceneTagsCoverageFull },
    { "jock", "Jocks & sports", DbSchema::kSceneTagsCoverageFull },
    { "sober", "Sober", DbSchema::kSceneTagsCoverageFull },
    { "elders", "Elders", DbSchema::kSceneTagsCoverageFull },
    { "geek", "Geeks & gaymers", DbSchema::kSceneTagsCoverageFull },
    { "furry", "Furries", DbSchema::kSceneTagsCoverageFull },
    { "bipoc", "BIPOC", DbSchema::kSceneTagsCoverageFull },
    { "sapphic", "Sapphic", DbSchema::kSceneTagsCoverageLinkOut },
    { "trans", "Trans", DbSchema::kSceneTagsCoverageLinkOut },
    { "qtpoc", "QTPOC", DbSchema::kSceneTagsCoverageLinkOut },
};

// GD1 §3 — slugs and regions verbatim, in GD1's order. GD1 lists slugs only, so
// the display names are the neighborhoods' common names.
constexpr NeighborhoodSeed kNeighborhoodSeeds[] = {
    { "capitol-hill", "Capitol Hill", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "first-hill", "First Hill", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "central-district", "Central District", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "downtown", "Downtown", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "sodo", "SODO", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "queen-anne", "Queen Anne", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "u-district", "U District", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "wallingford", "Wallingford", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "ballard", "Ballard", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "fremont", "Fremont", DbSchema::kNeighborhoodsRegionSeattleCore },
    { "beacon-hill", "Beacon Hill", DbSchema::kNeighborhoodsRegionSeattleSouth },
    { "columbia-city", "Columbia City", DbSchema::kNeighborhoodsRegionSeattleSouth },
    { "georgetown", "Georgetown", DbSchema::kNeighborhoodsRegionSeattleSouth },
    { "west-seattle", "West Seattle", DbSchema::kNeighborhoodsRegionSeattleSouth },
    { "white-center", "White Center", DbSchema::kNeighborhoodsRegionSeattleSouth },
    { "shoreline", "Shoreline", DbSchema::kNeighborhoodsRegionSeattleNorth },
    { "bellevue", "Bellevue", DbSchema::kNeighborhoodsRegionEastside },
    { "kirkland", "Kirkland", DbSchema::kNeighborhoodsRegionEastside },
    { "redmond", "Redmond", DbSchema::kNeighborhoodsRegionEastside },
    { "bothell", "Bothell", DbSchema::kNeighborhoodsRegionEastside },
    { "issaquah", "Issaquah", DbSchema::kNeighborhoodsRegionEastside },
    { "sammamish", "Sammamish", DbSchema::kNeighborhoodsRegionEastside },
    { "burien", "Burien", DbSchema::kNeighborhoodsRegionSouthKing },
    { "renton", "Renton", DbSchema::kNeighborhoodsRegionSouthKing },
    { "tukwila", "Tukwila", DbSchema::kNeighborhoodsRegionSouthKing },
};

}  // namespace

VocabularySeed SeededVocabulary() {
    return { kCategorySeeds, kSceneTagSeeds, kNeighborhoodSeeds };
}
