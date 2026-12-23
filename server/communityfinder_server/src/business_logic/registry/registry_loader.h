#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "business_logic/registry/registry_checker.h"
#include "business_logic/registry/registry_files.h"
#include "sql_util/database_access/database_helper.h"
#include "sql_util/database_access/transaction.h"

namespace Registry {

// What a load did.
struct RegistryLoadReport {
    // A row that was there already and says something else than its file. It was
    // left alone; a person carries the correction over in the editor.
    struct Difference {
        std::string slug;
        std::vector<std::string> keys;
    };
    struct Group {
        std::string label;  // "Venues"
        int added = 0;
        int alreadyThere = 0;
        std::vector<Difference> different;
        // Venues that were there without a guide profile and have one now. Each
        // is in alreadyThere: its own facts weren't touched.
        std::vector<std::string> gainedProfile;
    };
    struct Draft {
        std::string slug;
        std::string file;  // where a curator finds its sources
    };

    std::vector<Group> groups;  // in ArrayRules' order, listings and scene links
    Group pages;
    std::vector<Draft> drafts;  // the pages this load added
    int leftOut = 0;
    // Files gave feed settings, and event_sources has no columns for them.
    bool feedSettingsLeftOut = false;
};

// The database holds the sample data, so nothing was loaded.
class SampleDataPresent : public std::runtime_error {
public:
    SampleDataPresent();
};

// Something in the files doesn't fit this database, so nothing was loaded.
class RegistryLoadError : public std::runtime_error {
public:
    explicit RegistryLoadError(std::vector<RegistryProblem> problems);
    const std::vector<RegistryProblem>& Problems() const { return problems_; }

private:
    std::vector<RegistryProblem> problems_;
};

// The neighborhoods, scenes and categories this database has, enabled or not.
Vocabulary VocabularyFromDatabase(Transaction& transaction);

// Adds the files' rows and pages that aren't there yet. Never updates or deletes
// one that is. Pages arrive as drafts with no publish time; nothing in a file can
// publish one. Run CheckRegistry first: this only checks the vocabulary again,
// against the database.
//
// All of it or none: it works inside a savepoint, so when it throws, the caller's
// transaction is as it was and can still be used.
RegistryLoadReport LoadRegistry(
    Transaction& transaction, DatabaseHelper databaseHelper, const RegistryFiles& files);

}  // namespace Registry
