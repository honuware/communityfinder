#include "business_logic/registry/registry_checker.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <utility>

#include "business_logic/events/event_ical.h"
#include "business_logic/events/video_link.h"
#include "business_logic/registry/content_rules.h"
#include "business_logic/registry/content_text.h"
#include "business_logic/seeded_vocabulary.h"
#include "db_schema/fixed_lists.h"
#include "db_schema/freshness.h"
#include "db_schema/guide_links.h"
#include "db_schema/guide_pages.h"
#include "db_schema/service_listings.h"
#include "db_schema/venue_profiles.h"
#include "util/clock.h"
#include "util/date_time_util.h"

namespace Registry {

namespace {

constexpr std::size_t kDescriptionMaxCharacters = 600;

// Addresses on the site that name no row.
const std::set<std::string_view> kPlainPaths{
    "/", "/events", "/events/calendar", "/events/series", "/events/submit",
    "/guide", "/guide/venues", "/guide/orgs", "/guide/services", "/guide/neighborhoods",
    "/guide/graveyard", "/guide/onramp", "/tips",
};

std::string Quoted(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

bool IsSlug(std::string_view text) {
    if (text.empty() || text.front() == '-' || text.back() == '-'
        || text.find("--") != std::string_view::npos) {
        return false;
    }
    return std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

bool IsBlank(std::string_view text) {
    return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

std::string Joined(const std::vector<std::string>& values) {
    std::string joined;
    for (const std::string& value : values) joined += (joined.empty() ? "" : ", ") + value;
    return joined;
}

// A page's front matter as a row's values, so one set of checks does for both.
Json::JsonObject ValuesOf(const RegistryPage& page) {
    Json::JsonObject values;
    for (const auto& [key, value] : page.frontMatter.values) {
        if (const auto* text = std::get_if<std::string>(&value.data)) {
            values[key] = Json::Value(*text);
        } else if (const bool* yes = std::get_if<bool>(&value.data)) {
            values[key] = Json::Value(*yes);
        } else {
            Json::JsonArray items;
            for (const std::string& item : std::get<std::vector<std::string>>(value.data)) {
                items.push_back(Json::Value(item));
            }
            values[key] = Json::Value(std::move(items));
        }
    }
    return values;
}

// Where a problem with one key is: a row's place, or a page's line for the key.
using WhereOfKey = std::function<std::string(std::string_view key)>;

WhereOfKey WhereOf(const RegistryRow& row) {
    return [where = row.Where()](std::string_view) { return where; };
}

WhereOfKey WhereOf(const RegistryPage& page) {
    return [&page](std::string_view key) { return page.Where(page.LineOf(key)); };
}

class VocabularyChecker {
public:
    VocabularyChecker(const Vocabulary& vocabulary, std::vector<RegistryProblem>& problems)
        : vocabulary_(vocabulary), problems_(problems) {}

    void Values(const Json::JsonObject& values, const std::vector<KeyRule>& rules,
                const WhereOfKey& where, const std::string& prefix = "") {
        for (const KeyRule& rule : rules) {
            const std::string key = prefix + std::string(rule.key);
            auto check = [&](const std::string& slug, const std::set<std::string>& known,
                             std::string_view what) {
                if (!slug.empty() && !known.contains(slug)) {
                    problems_.push_back({ where(rule.key), key + " " + Quoted(slug) + " isn't a "
                                              + std::string(what) + " slug" });
                }
            };
            switch (rule.kind) {
                case ValueKind::kNeighborhood:
                    check(TextOf(values, rule.key), vocabulary_.neighborhoods, "neighborhood");
                    break;
                case ValueKind::kScene:
                    check(TextOf(values, rule.key), vocabulary_.scenes, "scene");
                    break;
                case ValueKind::kSceneList:
                    for (const std::string& slug : TextListOf(values, rule.key)) {
                        check(slug, vocabulary_.scenes, "scene");
                    }
                    break;
                case ValueKind::kCategoryList:
                    for (const std::string& slug : TextListOf(values, rule.key)) {
                        check(slug, vocabulary_.categories, "category");
                    }
                    break;
                case ValueKind::kProfile:
                    if (const Json::JsonObject* profile = ObjectOf(values, rule.key)) {
                        Values(*profile, ProfileKeys(), where, "profile.");
                    }
                    break;
                default:
                    break;
            }
        }
    }

private:
    const Vocabulary& vocabulary_;
    std::vector<RegistryProblem>& problems_;
};

class Checker {
public:
    Checker(const RegistryFiles& files, const Vocabulary& vocabulary,
            const DbSchema::DatabaseInfo& databaseInfo, std::string_view today)
        : files_(files), vocabulary_(vocabulary), today_(today) {
        std::vector<std::string_view> tables{
            DbSchema::kVenueProfilesTable, DbSchema::kGuidePagesTable };
        for (const ArrayRule& rule : ArrayRules()) {
            if (!rule.table.empty()) tables.push_back(rule.table);
        }
        for (DbSchema::FixedList& list : DbSchema::FixedLists(databaseInfo, tables)) {
            fixedLists_[list.table + "." + list.column] = std::move(list.values);
        }
        for (const RegistryRow& row : files.Rows(kBlockedDomainsArray)) {
            blockedDomains_.push_back(TextOf(row.values, "domain"));
        }
        for (const ArrayRule& rule : ArrayRules()) {
            if (!rule.listing) continue;
            std::set<std::string>& slugs = slugs_[rule.name];
            for (const RegistryRow& row : files.Rows(rule.name)) {
                slugs.insert(row.Slug());
                if (rule.name == kVenuesArray && Has(row.values, "profile")) {
                    profileSlugs_.insert(row.Slug());
                }
            }
        }
        for (const RegistryPage& page : files.pages) pageSlugs_.insert(page.Text("slug"));
    }

    std::vector<RegistryProblem> Run() {
        problems_ = files_.problems;
        for (const ArrayRule& rule : ArrayRules()) {
            for (const RegistryRow& row : files_.Rows(rule.name)) Row(rule, row);
        }
        for (const RegistryPage& page : files_.pages) Page(page);
        for (const ContentRulesRow& row : ContentRulesRows(files_)) MustNotLink(row);
        Repeats();
        return std::move(problems_);
    }

private:
    void Problem(std::string where, std::string message) {
        problems_.push_back({ std::move(where), std::move(message) });
    }

    // ---- what each row must be ----

    void Row(const ArrayRule& rule, const RegistryRow& row) {
        const WhereOfKey where = WhereOf(row);
        Keys(row.values, rule.keys, rule.table, where);
        if (rule.name != kBlockedDomainsArray) {
            const bool leftOut = rule.name == kLeftOutArray;
            Addresses(Json::Value(row.values), "", leftOut, row.Where());
        }
        Emails(Json::Value(row.values), "", row.Where());

        if (rule.listing) Verified(row, HasStatus(rule));
        if (rule.name == kVenuesArray) Venue(row);
        if (rule.name == kOrganizationsArray) {
            Closed(TextOf(row.values, "status"), row.values, "closure_note", row.Where());
        }
        if (rule.name == kServicesArray) Service(row);
        if (rule.name == kSeriesArray) Series(row);
        if (rule.name == kLeftOutArray) LeftOut(row);
        if (rule.name == kBlockedDomainsArray) BlockedDomain(row);
    }

    static bool HasStatus(const ArrayRule& rule) {
        return std::any_of(rule.keys.begin(), rule.keys.end(),
                           [](const KeyRule& key) { return key.key == "status"; });
    }

    // Every key is a known one, of the right type, with a value it can take.
    void Keys(const Json::JsonObject& values, const std::vector<KeyRule>& rules,
              std::string_view table, const WhereOfKey& where, const std::string& prefix = "") {
        for (const auto& [key, value] : values) {
            const auto rule = std::find_if(rules.begin(), rules.end(),
                                           [&](const KeyRule& each) { return each.key == key; });
            if (rule == rules.end()) {
                Problem(where(key), "unknown key " + Quoted(prefix + key));
                continue;
            }
            Value(value, *rule, table, where, prefix + key);
        }
        for (const KeyRule& rule : rules) {
            if (rule.required && !Has(values, rule.key)) {
                Problem(where(rule.key), "needs " + Quoted(prefix + std::string(rule.key)));
            }
        }
        VocabularyChecker(vocabulary_, problems_).Values(values, OwnVocabularyKeys(rules), where, prefix);
    }

    // A profile's keys are checked when its own object is.
    static std::vector<KeyRule> OwnVocabularyKeys(std::vector<KeyRule> rules) {
        std::erase_if(rules, [](const KeyRule& rule) { return rule.kind == ValueKind::kProfile; });
        return rules;
    }

    void Value(const Json::Value& value, const KeyRule& rule, std::string_view table,
               const WhereOfKey& where, const std::string& key) {
        const std::string at = where(rule.key);
        switch (rule.kind) {
            case ValueKind::kYesNo:
                if (!value.Is<bool>()) Problem(at, key + " must be true or false");
                return;
            case ValueKind::kNumber:
                Number(value, key, at);
                return;
            case ValueKind::kTextList:
            case ValueKind::kSceneList:
            case ValueKind::kCategoryList:
            case ValueKind::kAddressList:
                TextList(value, rule, key, at);
                return;
            case ValueKind::kLinks:
                Links(value, key, where, rule.key);
                return;
            case ValueKind::kProfile:
                if (const auto* profile = value.TryGet<Json::JsonObject>()) {
                    Keys(*profile, ProfileKeys(), DbSchema::kVenueProfilesTable, where, "profile.");
                } else {
                    Problem(at, key + " must be an object");
                }
                return;
            default:
                break;
        }

        const auto* text = value.TryGet<std::string>();
        if (text == nullptr) return Problem(at, key + " must be text");
        if (IsBlank(*text)) {
            return Problem(at, key + (rule.required ? " is empty" : " is empty; leave the key out"));
        }
        // The table helpers read these two words as SQL, not as text.
        if (*text == "NULL" || *text == DbSchema::kDatabaseInfoDefaultNow) {
            return Problem(at, key + " can't be exactly " + Quoted(*text));
        }
        switch (rule.kind) {
            case ValueKind::kSlug:
                if (!IsSlug(*text)) {
                    Problem(at, key + " " + Quoted(*text)
                                + " isn't kebab-case (a-z, 0-9 and single hyphens)");
                }
                break;
            case ValueKind::kAddress:
                if (!IsHttpAddress(*text)) {
                    Problem(at, key + " " + Quoted(*text) + " isn't an http(s) address");
                }
                break;
            case ValueKind::kDate:
                if (!IsCalendarDate(*text)) {
                    Problem(at, key + " " + Quoted(*text) + " isn't a date (YYYY-MM-DD)");
                } else if (*text > today_) {
                    Problem(at, key + " " + *text + " is in the future");
                }
                break;
            case ValueKind::kVenue:
                if (!slugs_[kVenuesArray].contains(*text)) {
                    Problem(at, key + " " + Quoted(*text) + " isn't a venue in these files");
                }
                break;
            default:
                break;
        }
        const auto list = fixedLists_.find(std::string(table) + "." + std::string(rule.column));
        if (list != fixedLists_.end()
            && std::find(list->second.begin(), list->second.end(), *text) == list->second.end()) {
            Problem(at, key + " " + Quoted(*text) + " isn't one of " + Joined(list->second));
        }
        if (rule.key == "price_band" && *text != "$" && *text != "$$" && *text != "$$$") {
            Problem(at, key + " " + Quoted(*text) + " isn't one of $, $$, $$$");
        }
        if (rule.key == "description" && CharacterCount(*text) > kDescriptionMaxCharacters) {
            Problem(at, key + " is " + std::to_string(CharacterCount(*text))
                        + " characters; the most is " + std::to_string(kDescriptionMaxCharacters));
        }
        // The site shows these as plain text, so a Markdown link would be read as typed.
        const bool plain = rule.key == "description" || rule.key == "crowd_vibe" || rule.key == "closure_note";
        if (plain && text->find("](") != std::string::npos) {
            Problem(at, key + " has a Markdown link, which the site would show as typed; name the page instead");
        } else if (rule.key == "description" || rule.key == "crowd_vibe") {
            for (const TextLink& link : FindLinks(*text)) InternalLink(link.target, at, key + " ");
        }
    }

    void Number(const Json::Value& value, const std::string& key, const std::string& at) {
        double number = 0;
        if (const auto* whole = value.TryGet<int64_t>()) number = static_cast<double>(*whole);
        else if (const auto* real = value.TryGet<double>()) number = *real;
        else return Problem(at, key + " must be a number");
        const double most = key == "latitude" ? 90 : 180;
        if (!(number >= -most && number <= most)) Problem(at, key + " is out of range");
    }

    void TextList(const Json::Value& value, const KeyRule& rule, const std::string& key,
                  const std::string& at) {
        const Json::JsonArray* items = value.TryGetArray();
        if (items == nullptr) return Problem(at, key + " must be a list");
        std::set<std::string> seen;
        for (const Json::Value& item : *items) {
            const auto* text = item.TryGet<std::string>();
            if (text == nullptr || IsBlank(*text)) {
                Problem(at, key + " must be a list of text, none of it empty");
                continue;
            }
            if (!seen.insert(*text).second) Problem(at, key + " has " + Quoted(*text) + " twice");
            if (rule.kind == ValueKind::kAddressList && !IsHttpAddress(*text)) {
                Problem(at, key + " " + Quoted(*text) + " isn't an http(s) address");
            }
        }
    }

    void Links(const Json::Value& value, const std::string& key, const WhereOfKey& where,
               std::string_view ruleKey) {
        const Json::JsonArray* items = value.TryGetArray();
        if (items == nullptr) return Problem(where(ruleKey), key + " must be a list");
        int index = 0;
        for (const Json::Value& item : *items) {
            const std::string name = key + "[" + std::to_string(index++) + "]";
            if (const auto* link = item.TryGet<Json::JsonObject>()) {
                Keys(*link, LinkKeys(), DbSchema::kGuideLinksTable, where, name + ".");
            } else {
                Problem(where(ruleKey), name + " must be an object");
            }
        }
    }

    // ---- what a row's values must be together ----

    void Verified(const RegistryRow& row, bool hasStatus) {
        const bool unverified = hasStatus
            && TextOf(row.values, "status") == DbSchema::kFreshnessStatusUnverified;
        const bool verified = Has(row.values, "verified_on");
        if (!verified && !unverified) {
            Problem(row.Where(), hasStatus
                ? "needs \"verified_on\", unless its status is unverified"
                : "needs \"verified_on\"");
        }
        const Json::JsonObject* profile = ObjectOf(row.values, "profile");
        const bool profileVerified = profile != nullptr && Has(*profile, "verified_on");
        if ((verified || profileVerified) && TextListOf(row.values, "sources").empty()) {
            Problem(row.Where(), "has verified_on but no sources");
        }
    }

    void Closed(const std::string& status, const Json::JsonObject& values,
                const std::string& key, const std::string& where) {
        if (status == DbSchema::kFreshnessStatusClosed && !Has(values, "closure_note")) {
            Problem(where, "is closed, so it needs " + Quoted(key));
        }
    }

    void Venue(const RegistryRow& row) {
        if (const Json::JsonObject* profile = ObjectOf(row.values, "profile")) {
            Closed(TextOf(row.values, "status"), *profile, "profile.closure_note", row.Where());
        }
        if (Has(row.values, "latitude") != Has(row.values, "longitude")) {
            Problem(row.Where(), "needs both latitude and longitude, or neither");
        }
    }

    void Service(const RegistryRow& row) {
        const std::string kind = TextOf(row.values, "service_kind");
        if (kind.empty()) return;
        const auto found = row.values.find("is_health");
        const bool* given = found == row.values.end() ? nullptr : found->second.TryGet<bool>();
        const bool isHealth = given == nullptr || *given;  // the column's default
        const bool everyday = kind == DbSchema::kServiceListingsServiceKindEverydayService;
        if (isHealth == everyday) {
            Problem(row.Where(), "is_health must be " + std::string(everyday ? "false" : "true")
                                     + " for " + kind);
        }
    }

    void Series(const RegistryRow& row) {
        const std::string url = TextOf(row.values, "video_url");
        if (url.empty()) return;
        const Events::VideoLinkResult result = Events::ParseVideoLink(url);
        if (!result.ok) {
            Problem(row.Where(), "video_url " + Quoted(url) + " isn't a YouTube or Vimeo video");
        } else if (result.link.canonicalUrl != url) {
            Problem(row.Where(), "video_url must be written " + result.link.canonicalUrl);
        }
    }

    void LeftOut(const RegistryRow& row) {
        const std::string kind = TextOf(row.values, "kind");
        if (kind.empty()) return;
        std::vector<std::string> kinds;
        for (const ArrayRule& rule : ArrayRules()) {
            if (rule.listing) kinds.emplace_back(rule.name);
        }
        if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) {
            Problem(row.Where(), "kind " + Quoted(kind) + " isn't one of " + Joined(kinds));
        } else if (slugs_[kind].contains(row.Slug())) {
            Problem(row.Where(), "is left out of " + kind + " and entered in it too");
        }
    }

    void BlockedDomain(const RegistryRow& row) {
        const std::string domain = TextOf(row.values, "domain");
        if (!domain.empty() && (!IsHttpAddress("https://" + domain) || domain != Lowered(domain)
                                || domain.find_first_of("/:?#") != std::string::npos)) {
            Problem(row.Where(), "domain " + Quoted(domain)
                                     + " must be a bare domain in lower case, like example.org");
        }
    }

    // ---- no blocked domain, no email address ----

    void Addresses(const Json::Value& value, const std::string& key, bool addressesOnly,
                   const std::string& where) {
        Strings(value, key, [&](const std::string& name, const std::string& text) {
            Blocked(text, addressesOnly || name == "note", name + " ", where);
        });
    }

    void Emails(const Json::Value& value, const std::string& key, const std::string& where) {
        Strings(value, key, [&](const std::string& name, const std::string& text) {
            if (HasEmailAddress(text)) Problem(where, name + " has an email address");
        });
    }

    void Blocked(std::string_view text, bool addressesOnly, const std::string& what,
                 const std::string& where) {
        for (const std::string& domain : blockedDomains_) {
            if (MentionsDomain(text, domain, addressesOnly)) {
                Problem(where, what + "has " + domain + ", a blocked domain");
            }
        }
    }

    static void Strings(const Json::Value& value, const std::string& key,
                        const std::function<void(const std::string&, const std::string&)>& use) {
        if (const auto* text = value.TryGet<std::string>()) {
            use(key, *text);
        } else if (const Json::JsonArray* items = value.TryGetArray()) {
            for (const Json::Value& item : *items) Strings(item, key, use);
        } else if (const auto* object = value.TryGet<Json::JsonObject>()) {
            for (const auto& [name, child] : *object) {
                Strings(child, key.empty() ? name : key + "." + name, use);
            }
        }
    }

    // ---- links to the site's own pages ----

    void InternalLink(const std::string& target, const std::string& where,
                      const std::string& what) {
        if (const std::string missing = MissingFrom(target); !missing.empty()) {
            Problem(where, what + "links to " + target + ", which isn't " + missing);
        }
    }

    // A rules row's must_not_link with a slip in it would forbid nothing. It may
    // name a whole folder ("/guide/venues/"), which no link can.
    void MustNotLink(const ContentRulesRow& row) {
        static const std::set<std::string_view> folders{
            "/guide/pages/", "/guide/places/", "/guide/scenes/", "/guide/sections/" };
        for (const std::string& address : TextListOf(*row.values, "must_not_link")) {
            std::string path(LinkPath(address));
            if (folders.contains(path) || folders.contains(path + "/")) continue;
            if (path.size() > 1 && path.back() == '/') path.pop_back();
            if (const std::string missing = MissingFrom(path); !missing.empty()) {
                Problem(row.where, "must_not_link: " + address + " isn't " + missing);
            }
        }
    }

    // What one of the site's own addresses should have named and doesn't: "a page
    // in these files". Empty for one that goes somewhere, or to another site.
    std::string MissingFrom(const std::string& target) {
        if (!target.starts_with("/")) return "";
        const std::string path(LinkPath(target));
        if (kPlainPaths.contains(path)) return "";

        struct Page {
            std::string_view prefix;
            const std::set<std::string>& slugs;
            std::string_view missing;
        };
        std::set<std::string> sections;
        const auto list = fixedLists_.find(std::string(DbSchema::kGuidePagesTable) + "."
                                           + std::string(DbSchema::kGuidePagesSection));
        if (list != fixedLists_.end()) sections.insert(list->second.begin(), list->second.end());
        const Page pages[] = {
            { "/guide/venues/", profileSlugs_, "a venue with a profile in these files" },
            { "/guide/orgs/", slugs_[kOrganizationsArray], "an organization in these files" },
            { "/guide/places/", slugs_[kPlacesArray], "a place in these files" },
            { "/guide/pages/", pageSlugs_, "a page in these files" },
            { "/events/series/", slugs_[kSeriesArray], "a series in these files" },
            { "/guide/scenes/", vocabulary_.scenes, "a scene" },
            { "/guide/neighborhoods/", vocabulary_.neighborhoods, "a neighborhood" },
            { "/guide/sections/", sections, "a guide section" },
        };
        for (const Page& page : pages) {
            if (!path.starts_with(page.prefix)) continue;
            const std::string slug = path.substr(page.prefix.size());
            const bool there = !slug.empty() && page.slugs.contains(slug);
            return there ? "" : std::string(page.missing);
        }
        return "a page on the site";
    }

    // ---- pages ----

    void Page(const RegistryPage& page) {
        for (const LineProblem& problem : page.frontMatter.problems) {
            Problem(page.Where(problem.line), problem.message);
        }
        const Json::JsonObject values = ValuesOf(page);
        // A page whose front matter wasn't found has one problem, not one a key.
        if (values.empty() && !page.frontMatter.problems.empty()) return;
        const WhereOfKey where = WhereOf(page);
        Keys(values, PageKeys(), DbSchema::kGuidePagesTable, where);
        if (Has(values, "sources") && TextListOf(values, "sources").empty()) {
            Problem(where("sources"), "sources needs at least one address");
        }
        for (const auto& [key, expected] :
             { std::pair<std::string_view, const std::string&>{ "slug", page.fileSlug },
               std::pair<std::string_view, const std::string&>{ "section", page.folderSection } }) {
            const std::string given = page.Text(key);
            if (!given.empty() && given != expected) {
                Problem(where(key), std::string(key) + " " + Quoted(given)
                                        + " doesn't match the file, which says " + Quoted(expected));
            }
        }
        if (page.Text("section") == DbSchema::kGuidePagesSectionAdult && !page.YesNo("adult")) {
            Problem(where("adult"), "is in the adult section, so it needs adult: true");
        }
        for (const auto& [key, value] : values) {
            Addresses(value, key, false, where(key));
            Emails(value, key, where(key));
        }

        const FrontMatter& matter = page.frontMatter;
        if (IsBlank(matter.body)) Problem(page.Where(matter.bodyLine), "has no body");
        if (matter.body == "NULL" || matter.body == DbSchema::kDatabaseInfoDefaultNow) {
            Problem(page.Where(matter.bodyLine), "body can't be exactly " + Quoted(matter.body));
        }
        int line = matter.bodyLine;
        for (const std::string& text : LinesOf(matter.body)) {
            if (HasEmailAddress(text)) Problem(page.Where(line), "has an email address");
            Blocked(text, false, "", page.Where(line));
            ++line;
        }
        for (const TextLink& link : FindLinks(matter.body)) {
            InternalLink(link.target, page.Where(matter.bodyLine + link.line - 1), "");
        }
    }

    // ---- the same thing twice, which the loader would skip without a word ----

    void Repeats() {
        std::map<std::string, std::string> first;
        auto once = [&](const std::string& id, const std::string& what, const std::string& where) {
            const auto [found, added] = first.emplace(id, where);
            if (!added) Problem(where, what + " is already used by " + found->second);
        };
        for (const ArrayRule& rule : ArrayRules()) {
            const std::string array(rule.name);
            for (const RegistryRow& row : files_.Rows(rule.name)) {
                const std::string slug = row.Slug();
                const std::string name = Lowered(TextOf(row.values, "name"));
                const std::string where = row.Where();
                if (rule.listing && !slug.empty()) once(array + "/" + slug, "slug " + Quoted(slug), where);
                if (rule.name == kVenuesArray && !name.empty()) {
                    once("venue name/" + name + "/" + Lowered(TextOf(row.values, "city")),
                         "the same name and city", where);
                }
                if (rule.name == kEventSourcesArray && !name.empty()) {
                    once("source name/" + name, "the same name", where);
                }
                if (rule.name == kSceneLinksArray) {
                    once("scene link/" + TextOf(row.values, "scene") + "/" + TextOf(row.values, "url"),
                         "the same scene and address", where);
                }
                if (rule.name == kLeftOutArray && !slug.empty()) {
                    once("left out/" + TextOf(row.values, "kind") + "/" + slug,
                         "slug " + Quoted(slug), where);
                }
            }
        }
        for (const RegistryPage& page : files_.pages) {
            const std::string slug = page.Text("slug");
            if (!slug.empty()) once("page/" + slug, "slug " + Quoted(slug), page.Where(page.LineOf("slug")));
        }
    }

    const RegistryFiles& files_;
    const Vocabulary& vocabulary_;
    const std::string today_;
    std::map<std::string, std::vector<std::string>> fixedLists_;  // by table.column
    std::vector<std::string> blockedDomains_;
    std::map<std::string_view, std::set<std::string>> slugs_;  // by array
    std::set<std::string> profileSlugs_;
    std::set<std::string> pageSlugs_;
    std::vector<RegistryProblem> problems_;
};

}  // namespace

Vocabulary VocabularyFromSeed() {
    const VocabularySeed seed = SeededVocabulary();
    Vocabulary vocabulary;
    for (const NeighborhoodSeed& each : seed.neighborhoods) {
        vocabulary.neighborhoods.emplace(each.slug);
    }
    for (const SceneTagSeed& each : seed.sceneTags) vocabulary.scenes.emplace(each.slug);
    for (const CategorySeed& each : seed.categories) vocabulary.categories.emplace(each.slug);
    return vocabulary;
}

std::vector<RegistryProblem> CheckRegistry(
    const RegistryFiles& files, const Vocabulary& vocabulary,
    const DbSchema::DatabaseInfo& databaseInfo, std::string_view today) {
    std::vector<RegistryProblem> problems = Checker(files, vocabulary, databaseInfo, today).Run();
    for (RegistryProblem& problem : CheckContentRules(files)) problems.push_back(std::move(problem));
    return problems;
}

std::vector<RegistryProblem> CheckVocabulary(
    const RegistryFiles& files, const Vocabulary& vocabulary) {
    std::vector<RegistryProblem> problems;
    VocabularyChecker checker(vocabulary, problems);
    for (const ArrayRule& rule : ArrayRules()) {
        for (const RegistryRow& row : files.Rows(rule.name)) {
            checker.Values(row.values, rule.keys, WhereOf(row));
        }
    }
    for (const RegistryPage& page : files.pages) {
        checker.Values(ValuesOf(page), PageKeys(), WhereOf(page));
    }
    return problems;
}

bool IsCalendarDate(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i != 4 && i != 7 && (text[i] < '0' || text[i] > '9')) return false;
    }
    const auto number = [&](std::size_t at, std::size_t length) {
        return std::stoi(std::string(text.substr(at, length)));
    };
    return std::chrono::year_month_day(std::chrono::year(number(0, 4)),
                                       std::chrono::month(static_cast<unsigned>(number(5, 2))),
                                       std::chrono::day(static_cast<unsigned>(number(8, 2)))).ok();
}

std::string TodayInSeattle() {
    // The date as a UTC midnight, so reading it back needs no time zone.
    const int64_t token = DateTimeUtil::LocalDateTokenUs(Util::NowUs(), Events::kEventsTimeZone);
    const std::chrono::year_month_day date(std::chrono::floor<std::chrono::days>(
        std::chrono::sys_time<std::chrono::microseconds>(std::chrono::microseconds(token))));
    char text[16];
    std::snprintf(text, sizeof(text), "%04d-%02u-%02u", static_cast<int>(date.year()),
                  static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
    return text;
}

}  // namespace Registry
