#pragma once

#include <span>
#include <string_view>

// The shared vocabularies a new database is seeded with: GD1 §1–§3, verbatim.
// Apart from the seed (create_app_tables.cpp) so the registry checker can hold
// the content files to the same slugs without a database.
//
// Slugs are load-bearing (URLs + cross-stream references); renaming one needs a
// cross-stream ping. Display names are free to edit. Each is in display order.

struct CategorySeed {
    std::string_view slug;
    std::string_view displayName;
};

struct SceneTagSeed {
    std::string_view slug;
    std::string_view displayName;
    std::string_view coverage;
};

struct NeighborhoodSeed {
    std::string_view slug;
    std::string_view displayName;
    std::string_view region;
};

struct VocabularySeed {
    std::span<const CategorySeed> categories;
    std::span<const SceneTagSeed> sceneTags;
    std::span<const NeighborhoodSeed> neighborhoods;
};

VocabularySeed SeededVocabulary();
