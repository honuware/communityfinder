#include "business_logic/registry/content_rules.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "business_logic/registry/content_blocks.h"
#include "business_logic/registry/content_text.h"
#include "business_logic/registry/registry_checker.h"

namespace Registry {

namespace {

constexpr int kExcerptMaxWords = 40;
constexpr int kReadWithinDays = 14;
constexpr std::string_view kAdultSectionPath = "/guide/sections/adult";
constexpr std::string_view kProfileEvidencePrefix = "venue-";

// Words that date badly or rank, unless a row's allow_words lists them.
constexpr std::string_view kBannedWords[] = {
    "newest", "recently", "currently", "best", "notorious", "vibrant", "hidden gem", "must-visit",
    "iconic",
};

// ---- the shape of the two files ----

enum class FieldKind {
    kText,
    kTextList,
    kYesNo,
    kCount,        // a whole number from 1
    kDate,
    kAddressList,  // the site's own addresses ("/guide/…") or http(s) ones
    kSiteList,     // the site's own addresses only
    kObject,
    kObjectList,
};

struct Field {
    std::string_view name;
    FieldKind kind = FieldKind::kText;
    bool required = false;
    std::vector<Field> fields;  // an object's own
};

const std::vector<Field>& RulesFields() {
    static const Field words{ "words", FieldKind::kObject, true,
                              { { "min", FieldKind::kCount, true }, { "max", FieldKind::kCount, true } } };
    static const std::vector<Field> fields{
        { "pages", FieldKind::kObjectList, false, {
            { "slug", FieldKind::kText, true },
            { "section" },
            { "adult", FieldKind::kYesNo },
            { "volatility_tier" },
            { "scene_tags", FieldKind::kTextList },
            words,
            { "headings", FieldKind::kTextList },
            { "must_say", FieldKind::kTextList },
            { "must_not_say", FieldKind::kTextList },
            { "must_link", FieldKind::kAddressList },
            { "must_not_link", FieldKind::kAddressList },
            { "wants_links", FieldKind::kSiteList },
            { "allow_words", FieldKind::kTextList },
            { "not_a_bar", FieldKind::kObjectList, false,
              { { "slug", FieldKind::kText, true }, { "reason", FieldKind::kText, true } } },
            { "refresh_first" },
        } },
        { "profiles", FieldKind::kObjectList, false, {
            { "slug", FieldKind::kText, true },
            words,
            { "short_because" },
            { "must_say", FieldKind::kTextList },
            { "must_not_say", FieldKind::kTextList },
        } },
    };
    return fields;
}

const std::vector<Field>& EvidenceFields() {
    static const std::vector<Field> fields{
        { "claims", FieldKind::kObjectList, true, {
            { "text", FieldKind::kText, true },
            { "source", FieldKind::kText, true },
            { "read_on", FieldKind::kDate, true },
            { "excerpt", FieldKind::kText, true },
        } },
        { "needs_a_person", FieldKind::kObjectList, false, {
            { "what", FieldKind::kText, true },
            { "who", FieldKind::kText, true },
            { "how", FieldKind::kText, true },
        } },
    };
    return fields;
}

std::string Quoted(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

std::string Joined(const std::vector<std::string>& values) {
    std::string joined;
    for (const std::string& value : values) joined += (joined.empty() ? "" : ", ") + value;
    return joined;
}

// The start of a paragraph, enough to find it by.
std::string Start(const std::string& text) {
    constexpr std::size_t kLength = 60;
    if (text.size() <= kLength) return Quoted(text);
    return Quoted(text.substr(0, text.rfind(' ', kLength) == std::string::npos
                                     ? kLength : text.rfind(' ', kLength)) + "...");
}

// Each item of a list that's an object, with its place in the list.
template <typename Do>
void EachObject(const Json::JsonObject& values, std::string_view key, Do&& act) {
    const auto found = values.find(std::string(key));
    if (found == values.end()) return;
    const Json::JsonArray* items = found->second.TryGetArray();
    if (items == nullptr) return;
    int index = 0;
    for (const Json::Value& item : *items) {
        if (const auto* object = item.TryGet<Json::JsonObject>()) act(*object, index);
        ++index;
    }
}

std::string Item(const std::string& where, std::string_view list, int index) {
    return where + " " + std::string(list) + "[" + std::to_string(index) + "]";
}

std::optional<int64_t> CountOf(const Json::JsonObject& values, std::string_view key) {
    const auto found = values.find(std::string(key));
    if (found == values.end()) return std::nullopt;
    const auto* count = found->second.TryGet<int64_t>();
    return count != nullptr ? std::optional<int64_t>(*count) : std::nullopt;
}

// One rules file's rows.
std::vector<ContentRulesRow> RowsOf(const ContentCheckFile& file) {
    std::vector<ContentRulesRow> rows;
    for (const std::string_view list : { "pages", "profiles" }) {
        EachObject(file.values, list, [&](const Json::JsonObject& values, int index) {
            const std::string slug = TextOf(values, "slug");
            rows.push_back({ list == "profiles", slug,
                             Item(file.file, list, index) + (slug.empty() ? "" : " " + slug), &values });
        });
    }
    return rows;
}

// ---- the pages and listings a link can name ----

struct SitePage {
    bool adult = false;
};

// By address: every page, and every listing that has a page.
std::map<std::string, SitePage> SitePagesOf(const RegistryFiles& files) {
    const auto yes = [](const Json::JsonObject& values) {
        const auto found = values.find("adult");
        const bool* adult = found == values.end() ? nullptr : found->second.TryGet<bool>();
        return adult != nullptr && *adult;
    };
    std::map<std::string, SitePage> pages;
    for (const RegistryRow& row : files.Rows(kVenuesArray)) {
        if (const Json::JsonObject* profile = ObjectOf(row.values, "profile")) {
            pages["/guide/venues/" + row.Slug()] = { yes(*profile) };
        }
    }
    for (const RegistryRow& row : files.Rows(kOrganizationsArray)) {
        pages["/guide/orgs/" + row.Slug()] = { yes(row.values) };
    }
    for (const RegistryRow& row : files.Rows(kPlacesArray)) {
        pages["/guide/places/" + row.Slug()] = { yes(row.values) };
    }
    for (const RegistryRow& row : files.Rows(kSeriesArray)) {
        pages["/events/series/" + row.Slug()] = {};
    }
    for (const RegistryPage& page : files.pages) {
        pages["/guide/pages/" + page.fileSlug] = { page.YesNo("adult") };
    }
    return pages;
}

// The addresses under which a page can be missing because nobody wrote it yet.
bool IsSitePageAddress(std::string_view address) {
    for (std::string_view prefix : { "/guide/venues/", "/guide/orgs/", "/guide/places/",
                                     "/events/series/", "/guide/pages/" }) {
        if (address.starts_with(prefix) && address.size() > prefix.size()) return true;
    }
    return false;
}

bool IsOwnAddress(std::string_view address) {
    return address.starts_with("/") && !address.starts_with("//");
}

// An address without what doesn't change where it goes: http or https, www., a
// final slash, and for the site's own its ?query and #heading.
std::string PlainAddress(std::string_view address) {
    if (IsOwnAddress(address)) address = LinkPath(address);
    std::string plain(address);
    if (const std::size_t scheme = plain.find("://"); scheme != std::string::npos) {
        const std::size_t end = plain.find_first_of("/?#", scheme + 3);
        std::string host = Lowered(std::string_view(plain).substr(
            scheme + 3, end == std::string::npos ? end : end - scheme - 3));
        if (host.starts_with("www.")) host.erase(0, 4);
        plain = "//" + host + (end == std::string::npos ? "" : plain.substr(end));
    }
    if (plain.size() > 1 && plain.back() == '/') plain.pop_back();
    return plain;
}

bool IsUnder(const std::string& link, const std::string& address) {
    return link.starts_with(address) && link.starts_with("//") == address.starts_with("//")
        && (link.size() == address.size() || address == "/"
            || std::string_view("/?#").find(link[address.size()]) != std::string_view::npos);
}

// A site's address with no path stands for any page of it.
bool MeetsLink(const std::string& link, const std::string& wanted) {
    const bool wholeSite = wanted.starts_with("//") && wanted.find('/', 2) == std::string::npos;
    return wholeSite ? IsUnder(link, wanted) : link == wanted;
}

// The path of a link that may be the site's own, also when it's written in full.
std::string SitePath(const std::string& target) {
    std::string path = PlainAddress(target);
    if (path.starts_with("//")) {
        const std::size_t slash = path.find('/', 2);
        path = slash == std::string::npos ? "/" : path.substr(slash);
    }
    path = std::string(LinkPath(path));
    if (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

// ---- one page's body, or one profile's texts ----

struct Part {
    std::vector<TextBlock> blocks;
    std::function<std::string(int line)> where;
};

struct Written {
    std::string slug;
    bool adult = false;
    std::vector<std::string> sources;
    std::string verifiedOn;
    std::vector<Part> parts;

    // Where to say something is missing: the text's first line.
    std::string Beginning() const { return parts.front().where(1); }
};

Written WrittenPage(const RegistryPage& page) {
    Written written{ page.fileSlug, page.YesNo("adult"), page.TextList("sources"),
                     page.Text("verified_on"), {} };
    written.parts.push_back({ BlocksOf(page.frontMatter.body), [&page](int line) {
        return page.Where(page.frontMatter.bodyLine + line - 1);
    } });
    return written;
}

Written WrittenProfile(const RegistryRow& row, const Json::JsonObject& profile) {
    const auto adult = profile.find("adult");
    const bool* yes = adult == profile.end() ? nullptr : adult->second.TryGet<bool>();
    Written written{ row.Slug(), yes != nullptr && *yes, TextListOf(row.values, "sources"),
                     TextOf(Has(profile, "verified_on") ? profile : row.values, "verified_on"), {} };
    for (const std::string key : { "crowd_vibe", "closure_note" }) {
        const std::string text = TextOf(profile, key);
        // The first is there even when empty, to say what's missing from it.
        if (text.empty() && (key != "crowd_vibe" || Has(profile, "closure_note"))) continue;
        written.parts.push_back({ BlocksOf(text), [where = row.Where(), key](int line) {
            return where + " " + key + " line " + std::to_string(line);
        } });
    }
    if (written.parts.empty()) {
        written.parts.push_back({ {}, [where = row.Where()](int) { return where + " crowd_vibe"; } });
    }
    return written;
}

class RulesChecker {
public:
    explicit RulesChecker(const RegistryFiles& files)
        : files_(files), sitePages_(SitePagesOf(files)) {}

    std::vector<RegistryProblem> Run() {
        for (const ContentCheckFile& file : files_.rules) RulesShape(file);
        for (const ContentCheckFile& file : files_.evidence) EvidenceShape(file);
        for (const auto* folder : { &files_.rules, &files_.evidence }) {
            for (const ContentCheckFile& file : *folder) Emails(Json::Value(file.values), "", file.file);
        }

        std::map<std::string, std::string> rowOf;  // evidence name to its row's place
        for (const ContentRulesRow& row : ContentRulesRows(files_)) {
            if (row.slug.empty()) continue;  // the shape said so
            const std::string evidence = EvidenceName(row);
            const auto [first, added] = rowOf.emplace(evidence, row.where);
            if (!added) {
                Problem(row.where, "slug: already has rules, in " + first->second);
                continue;
            }
            if (row.profile) Profile(row);
            else Page(row);
        }
        for (const ContentCheckFile& file : files_.evidence) {
            if (!rowOf.contains(file.name)) {
                Problem(file.file, "evidence: no rules row is for this file. It's named "
                                   "{slug}.json for a page and venue-{slug}.json for a profile");
            }
        }
        return std::move(problems_);
    }

private:
    void Problem(std::string where, std::string message) {
        problems_.push_back({ std::move(where), std::move(message) });
    }

    static std::string EvidenceName(const ContentRulesRow& row) {
        return (row.profile ? std::string(kProfileEvidencePrefix) : "") + row.slug;
    }

    // ---- shapes ----

    void RulesShape(const ContentCheckFile& file) {
        Shape(file.values, RulesFields(), file.file, "");
        if (RowsOf(file).empty()) {
            Problem(file.file, "has no row in pages or profiles");
        }
        for (const ContentRulesRow& row : RowsOf(file)) {
            const Json::JsonObject* words = ObjectOf(*row.values, "words");
            if (words == nullptr) continue;
            const auto min = CountOf(*words, "min");
            const auto max = CountOf(*words, "max");
            if (min && max && *min > *max) Problem(row.where, "words: min is more than max");
        }
    }

    void EvidenceShape(const ContentCheckFile& file) {
        Shape(file.values, EvidenceFields(), file.file, "");
        const auto claims = file.values.find("claims");
        if (claims == file.values.end()) return;
        const Json::JsonArray* list = claims->second.TryGetArray();
        if (list != nullptr && list->empty()) {
            Problem(file.file, "claims: is empty. List each fact the text states, with its source");
        }
    }

    // In any text, an unknown field's too. It never repeats the address.
    void Emails(const Json::Value& value, const std::string& name, const std::string& where) {
        if (const auto* text = value.TryGet<std::string>()) {
            if (HasEmailAddress(*text)) Problem(where, name + ": has an email address");
        } else if (const Json::JsonArray* items = value.TryGetArray()) {
            int index = 0;
            for (const Json::Value& item : *items) {
                const bool object = item.TryGet<Json::JsonObject>() != nullptr;
                Emails(item, object ? "" : name, object ? Item(where, name, index) : where);
                ++index;
            }
        } else if (const auto* object = value.TryGet<Json::JsonObject>()) {
            for (const auto& [key, child] : *object) {
                Emails(child, name.empty() ? key : name + "." + key, where);
            }
        }
    }

    void Shape(const Json::JsonObject& values, const std::vector<Field>& fields,
               const std::string& where, const std::string& prefix) {
        for (const auto& [key, value] : values) {
            const auto field = std::find_if(fields.begin(), fields.end(),
                                            [&](const Field& each) { return each.name == key; });
            if (field == fields.end()) Problem(where, prefix + key + ": unknown field");
            else Value(value, *field, where, prefix + key);
        }
        for (const Field& field : fields) {
            if (field.required && !Has(values, field.name)) {
                Problem(where, prefix + std::string(field.name) + ": is required");
            }
        }
    }

    void Value(const Json::Value& value, const Field& field, const std::string& where,
               const std::string& name) {
        const auto must = [&](std::string_view what) {
            Problem(where, name + ": must be " + std::string(what));
        };
        switch (field.kind) {
            case FieldKind::kText:
                if (!HasText(value)) must("text, and not blank");
                break;
            case FieldKind::kYesNo:
                if (value.TryGet<bool>() == nullptr) must("true or false");
                break;
            case FieldKind::kCount: {
                const auto* count = value.TryGet<int64_t>();
                if (count == nullptr || *count < 1) must("a whole number from 1");
                break;
            }
            case FieldKind::kDate: {
                const auto* text = value.TryGet<std::string>();
                if (text == nullptr || !IsCalendarDate(*text)) must("a date, YYYY-MM-DD");
                break;
            }
            case FieldKind::kTextList:
            case FieldKind::kAddressList:
            case FieldKind::kSiteList: {
                const Json::JsonArray* items = value.TryGetArray();
                if (items == nullptr || !std::all_of(items->begin(), items->end(), HasText)) {
                    must("a list of text, none of it blank");
                    break;
                }
                for (const Json::Value& item : *items) {
                    const std::string& text = *item.TryGet<std::string>();
                    if (field.kind == FieldKind::kSiteList && !IsSitePageAddress(text)) {
                        Problem(where, name + ": " + Quoted(text)
                                           + " isn't the address of a page or listing, such as "
                                             "/guide/pages/new-to-sober");
                    } else if (field.kind == FieldKind::kAddressList && !IsOwnAddress(text)
                               && !IsHttpAddress(text)) {
                        Problem(where, name + ": " + Quoted(text)
                                           + " must start with /, https:// or http://");
                    }
                }
                break;
            }
            case FieldKind::kObject:
                if (const auto* object = value.TryGet<Json::JsonObject>()) {
                    Shape(*object, field.fields, where, name + ".");
                } else {
                    must("an object");
                }
                break;
            case FieldKind::kObjectList: {
                const Json::JsonArray* items = value.TryGetArray();
                if (items == nullptr) {
                    must("a list");
                    break;
                }
                int index = 0;
                for (const Json::Value& item : *items) {
                    const std::string at = Item(where, name, index++);
                    if (const auto* object = item.TryGet<Json::JsonObject>()) {
                        const std::string slug = TextOf(*object, "slug");
                        Shape(*object, field.fields, at + (slug.empty() ? "" : " " + slug), "");
                    } else {
                        Problem(at, "must be an object");
                    }
                }
                break;
            }
        }
    }

    // Text with something to read in it: "**" has nothing, so nothing would match.
    static bool HasText(const Json::Value& value) {
        const auto* text = value.TryGet<std::string>();
        return text != nullptr && !PlainText(*text).empty();
    }

    // ---- a page ----

    void Page(const ContentRulesRow& row) {
        const auto page = std::find_if(files_.pages.begin(), files_.pages.end(),
            [&](const RegistryPage& each) { return each.fileSlug == row.slug; });
        if (page == files_.pages.end()) {
            Problem(row.where, "slug: there is no page " + Quoted(row.slug) + " in content");
            return;
        }
        // Without its front matter there is no page to check, and that's reported.
        if (page->frontMatter.values.empty() && !page->frontMatter.problems.empty()) return;
        FrontMatterEquals(*page, *row.values);
        Banned(PlainText(page->Text("title")), *row.values, page->Where(page->LineOf("title")));
        const Written written = WrittenPage(*page);
        Words(written, *row.values, false);
        Headings(written, *row.values);
        Links(written, *row.values);
        NotABar(row);
        EveryText(written, *row.values);
        Evidence(written, row);
    }

    void FrontMatterEquals(const RegistryPage& page, const Json::JsonObject& rules) {
        const auto differs = [&](std::string_view key, const std::string& has, const std::string& wanted) {
            Problem(page.Where(page.LineOf(key)), std::string(key) + ": is " + has
                                                      + ", and the rules say " + wanted);
        };
        for (std::string_view key : { "section", "volatility_tier" }) {
            const std::string wanted = TextOf(rules, key);
            const std::string has = page.Text(key);
            if (!wanted.empty() && has != wanted) {
                differs(key, has.empty() ? "left out" : Quoted(has), Quoted(wanted));
            }
        }
        if (const auto adult = rules.find("adult"); adult != rules.end()) {
            const bool* wanted = adult->second.TryGet<bool>();
            if (wanted != nullptr && *wanted != page.YesNo("adult")) {
                differs("adult", *wanted ? "false" : "true", *wanted ? "true" : "false");
            }
        }
        if (Has(rules, "scene_tags")) {
            const std::vector<std::string> has = page.TextList("scene_tags");
            const std::vector<std::string> wanted = TextListOf(rules, "scene_tags");
            if (std::set<std::string>(has.begin(), has.end())
                != std::set<std::string>(wanted.begin(), wanted.end())) {
                differs("scene_tags", "[" + Joined(has) + "]", "[" + Joined(wanted) + "]");
            }
        }
    }

    void Headings(const Written& written, const Json::JsonObject& rules) {
        const Part& body = written.parts.front();
        const auto isHeading = [](const TextBlock& block, const std::string& text) {
            return block.kind == BlockKind::kHeading && block.text == text;
        };
        auto next = body.blocks.begin();
        std::string before;
        for (const std::string& heading : TextListOf(rules, "headings")) {
            const std::string text = PlainText(heading);
            const auto is = [&](const TextBlock& block) { return isHeading(block, text); };
            const auto found = std::find_if(next, body.blocks.end(), is);
            if (found != body.blocks.end()) {
                next = found + 1;
                before = heading;
                continue;
            }
            const auto earlier = std::find_if(body.blocks.begin(), body.blocks.end(), is);
            if (earlier == body.blocks.end()) {
                Problem(written.Beginning(), "headings: there is no heading " + Quoted(heading));
            } else {
                Problem(body.where(earlier->line), "headings: " + Quoted(heading)
                                                       + " must come after " + Quoted(before));
            }
        }
    }

    void Links(const Written& written, const Json::JsonObject& rules) {
        std::vector<std::pair<std::string, std::string>> links;  // plain address, where
        for (const Part& part : written.parts) {
            for (const TextBlock& block : part.blocks) {
                for (const TextLink& link : FindLinks(block.raw)) {
                    links.emplace_back(PlainAddress(link.target), part.where(block.line + link.line - 1));
                }
            }
        }
        for (const std::string& wanted : TextListOf(rules, "must_link")) {
            if (std::none_of(links.begin(), links.end(), [&](const auto& link) {
                    return MeetsLink(link.first, PlainAddress(wanted));
                })) {
                Problem(written.Beginning(), "must_link: nothing links to " + wanted);
            }
        }
        for (const std::string& unwanted : TextListOf(rules, "must_not_link")) {
            for (const auto& [link, where] : links) {
                if (IsUnder(link, PlainAddress(unwanted))) {
                    Problem(where, "must_not_link: links to " + unwanted
                                       + (link == PlainAddress(unwanted) ? "" : " (" + link + ")"));
                }
            }
        }
    }

    void NotABar(const ContentRulesRow& row) {
        EachObject(*row.values, "not_a_bar", [&](const Json::JsonObject& venue, int index) {
            const std::string slug = TextOf(venue, "slug");
            if (!slug.empty() && !sitePages_.contains("/guide/venues/" + slug)) {
                Problem(Item(row.where, "not_a_bar", index),
                        "not_a_bar: there is no venue " + Quoted(slug) + " with a profile");
            }
        });
    }

    // ---- a venue's profile ----

    void Profile(const ContentRulesRow& row) {
        const std::vector<RegistryRow>& venues = files_.Rows(kVenuesArray);
        const auto venue = std::find_if(venues.begin(), venues.end(), [&](const RegistryRow& each) {
            return each.Slug() == row.slug && ObjectOf(each.values, "profile") != nullptr;
        });
        if (venue == venues.end()) {
            Problem(row.where, "slug: there is no venue " + Quoted(row.slug) + " with a profile in registry");
            return;
        }
        const Written written = WrittenProfile(*venue, *ObjectOf(venue->values, "profile"));
        Words(written, *row.values, Has(*row.values, "short_because"));
        EveryText(written, *row.values);
        Evidence(written, row);
    }

    // ---- both ----

    void Words(const Written& written, const Json::JsonObject& rules, bool mayBeShort) {
        const Json::JsonObject* range = ObjectOf(rules, "words");
        if (range == nullptr) return;
        int64_t count = 0;
        for (const Part& part : written.parts) {
            for (const TextBlock& block : part.blocks) {
                if (block.kind != BlockKind::kHeading) count += WordCount(block.text);
            }
        }
        const int64_t min = mayBeShort ? 1 : CountOf(*range, "min").value_or(1);
        const int64_t max = CountOf(*range, "max").value_or(count);
        if (count < min || count > max) {
            Problem(written.Beginning(), "words: has " + std::to_string(count)
                                             + ", and the rules say " + std::to_string(min) + " to "
                                             + std::to_string(max));
        }
    }

    // What holds for any text: the words, each paragraph's facts, and the links.
    void EveryText(const Written& written, const Json::JsonObject& rules) {
        for (const std::string& phrase : TextListOf(rules, "must_say")) {
            const std::string wanted = Lowered(PlainText(phrase));
            const bool said = std::any_of(written.parts.begin(), written.parts.end(), [&](const Part& part) {
                return std::any_of(part.blocks.begin(), part.blocks.end(), [&](const TextBlock& block) {
                    return HasWords(Lowered(block.text), wanted);
                });
            });
            if (!said) Problem(written.Beginning(), "must_say: doesn't say " + Quoted(phrase));
        }
        for (const Part& part : written.parts) {
            for (const TextBlock& block : part.blocks) {
                const std::string where = part.where(block.line);
                for (const std::string& phrase : TextListOf(rules, "must_not_say")) {
                    if (HasWords(Lowered(block.text), Lowered(PlainText(phrase)))) {
                        Problem(where, "must_not_say: says " + Quoted(phrase));
                    }
                }
                Banned(block.text, rules, where);
                Dated(part, block, where);
                Markup(block, part);
                AdultLinks(written, block, part);
            }
        }
    }

    void Banned(const std::string& text, const Json::JsonObject& rules, const std::string& where) {
        // "hidden-gem" and "must visit" are the same words.
        const auto spaced = [](std::string_view words) {
            std::string plain = Lowered(PlainText(words));
            std::replace(plain.begin(), plain.end(), '-', ' ');
            return plain;
        };
        std::set<std::string> allowed;
        for (const std::string& word : TextListOf(rules, "allow_words")) allowed.insert(spaced(word));
        for (std::string_view word : kBannedWords) {
            if (!allowed.contains(spaced(word)) && HasWords(spaced(text), spaced(word))) {
                Problem(where, "allow_words: says " + Quoted(word)
                                   + ", which needs a reason to be here. Reword it, or list it in allow_words");
            }
        }
    }

    void Dated(const Part& part, const TextBlock& block, const std::string& where) {
        if (block.kind == BlockKind::kHeading) return;
        const std::vector<std::string> facts = ChangingFacts(block.text);
        if (facts.empty() || HasDate(block.text)
            || std::any_of(block.introducedBy.begin(), block.introducedBy.end(), [&](std::size_t at) {
                   return HasDate(part.blocks[at].text);
               })) {
            return;
        }
        Problem(where, "date: " + Start(block.text) + " has " + Joined(facts)
                           + " and no date. Add one (January 2027, 1/2027 or 1/15/2027) there, in the "
                             "line above its list, or in its table's heading row");
    }

    void Markup(const TextBlock& block, const Part& part) {
        // Read from the whole block: a link's text can run over lines.
        const std::vector<TextLink> links = FindLinks(block.raw);
        int line = 0;  // of the block, from 1
        for (const std::string& text : LinesOf(block.raw)) {
            const std::string where = part.where(block.line + line++);
            if (text.find("![") != std::string::npos) Problem(where, "images: has an image");
            for (std::size_t at = text.find('<'); at != std::string::npos; at = text.find('<', at + 1)) {
                const std::string_view tag = std::string_view(text).substr(at + 1);
                const char first = tag.empty() ? ' ' : Lowered(tag.substr(0, 1)).front();
                if (tag.starts_with("https://") || tag.starts_with("http://")
                    || !((first >= 'a' && first <= 'z') || first == '/' || first == '!' || first == '?')) {
                    continue;
                }
                Problem(where, "html: has HTML (" + std::string(tag.substr(0, tag.find('>'))) + ")");
                break;
            }
            const std::size_t start = text.find_first_not_of(' ');
            if (start != std::string::npos && text[start] == '[' && text.find("]:", start) != std::string::npos
                && text.find("]:", start) == text.find(']', start)) {
                Problem(where, "links: has a link's address on a line of its own. Write each link "
                               "as [text](address)");
            }
            for (const TextLink& link : links) {
                // A bare www. address is given an http:// it wasn't written with.
                if (link.line != line || IsOwnAddress(link.target) || link.target.starts_with("#")
                    || (IsHttpAddress(link.target) && text.find(link.target) != std::string::npos)) {
                    continue;
                }
                Problem(where, "links: " + Quoted(link.target)
                                   + " must start with https:// or http://, or with / for this site");
            }
        }
    }

    void AdultLinks(const Written& written, const TextBlock& block, const Part& part) {
        if (written.adult) return;
        const std::vector<TextLink> links = FindLinks(block.raw);
        for (const TextLink& link : links) {
            const std::string path = SitePath(link.target);
            const std::string where = part.where(block.line + link.line - 1);
            if (path == kAdultSectionPath) {
                if (block.kind != BlockKind::kParagraph || links.size() != 1) {
                    Problem(where, "adult: " + std::string(kAdultSectionPath)
                                       + " can only be linked from a paragraph with no other link");
                }
            } else if (const auto page = sitePages_.find(path);
                       page != sitePages_.end() && page->second.adult) {
                Problem(where, "adult: links to " + link.target
                                   + ", which is 18+, and this isn't. Link "
                                   + std::string(kAdultSectionPath) + " in a paragraph of its own");
            }
        }
    }

    // ---- the evidence ----

    void Evidence(const Written& written, const ContentRulesRow& row) {
        const std::string name = EvidenceName(row);
        const auto file = std::find_if(files_.evidence.begin(), files_.evidence.end(),
            [&](const ContentCheckFile& each) { return each.name == name; });
        if (file == files_.evidence.end()) {
            Problem(written.Beginning(), "evidence: there is no content_evidence/" + name + ".json");
            // Every fact would be reported as well, and that file is the answer to all.
            return;
        }
        std::vector<std::string> claims;
        std::vector<std::pair<std::string, std::string>> readOn;  // date, where
        EachObject(file->values, "claims", [&](const Json::JsonObject& claim, int index) {
            const std::string where = Item(file->file, "claims", index);
            Claim(written, claim, where);
            if (std::string text = PlainText(TextOf(claim, "text")); !text.empty()) {
                claims.push_back(std::move(text));
            }
            if (std::string date = TextOf(claim, "read_on"); IsCalendarDate(date)) {
                readOn.emplace_back(std::move(date), where);
            }
        });
        for (const Part& part : written.parts) {
            for (const TextBlock& block : part.blocks) {
                if (block.kind == BlockKind::kHeading) continue;
                const std::vector<std::string> facts = FactsToSupport(block.text);
                if (facts.empty() || std::any_of(claims.begin(), claims.end(), [&](const std::string& claim) {
                        return HasWords(block.text, claim);
                    })) {
                    continue;
                }
                Problem(part.where(block.line), "claims: " + Start(block.text) + " has " + Joined(facts)
                                                    + ", and no claim in " + file->file + " is in it");
            }
        }
        ReadDates(written, readOn);
    }

    void Claim(const Written& written, const Json::JsonObject& claim, const std::string& where) {
        const std::string text = TextOf(claim, "text");
        const std::string plain = PlainText(text);
        const bool there = std::any_of(written.parts.begin(), written.parts.end(), [&](const Part& part) {
            return std::any_of(part.blocks.begin(), part.blocks.end(), [&](const TextBlock& block) {
                return HasWords(block.text, plain);
            });
        });
        if (!plain.empty() && !there) {
            Problem(where, "text: " + Start(plain) + " isn't in " + written.slug
                               + " word for word, inside one paragraph, list item or table row");
        }
        const std::string source = TextOf(claim, "source");
        if (!source.empty()
            && std::find(written.sources.begin(), written.sources.end(), source) == written.sources.end()) {
            Problem(where, "source: " + source + " isn't in the sources of " + written.slug);
        }
        const std::string excerpt = PlainText(TextOf(claim, "excerpt"));
        if (excerpt.empty()) return;  // the shape said so
        // Every piece counts here, a web address too: it's all someone else's text.
        const auto pieces = std::count(excerpt.begin(), excerpt.end(), ' ') + 1;
        if (pieces > kExcerptMaxWords) {
            Problem(where, "excerpt: has " + std::to_string(pieces) + " words, and "
                               + std::to_string(kExcerptMaxWords) + " is the most");
        }
    }

    void ReadDates(const Written& written, const std::vector<std::pair<std::string, std::string>>& readOn) {
        // Without a date (an unverified venue) there is nothing to compare with;
        // CheckRegistry says when there should be one.
        if (readOn.empty() || !IsCalendarDate(written.verifiedOn)) return;
        const std::string latest = std::max_element(readOn.begin(), readOn.end())->first;
        if (latest != written.verifiedOn) {
            Problem(written.Beginning(), "verified_on: is " + written.verifiedOn
                                             + ", and the latest read_on is " + latest);
        }
        for (const auto& [date, where] : readOn) {
            if (Days(written.verifiedOn) - Days(date) > std::chrono::days(kReadWithinDays)) {
                Problem(where, "read_on: " + date + " is more than " + std::to_string(kReadWithinDays)
                                   + " days before the verified_on of " + written.slug + ", "
                                   + written.verifiedOn);
            }
        }
    }

    static std::chrono::sys_days Days(const std::string& date) {
        return std::chrono::year_month_day(
            std::chrono::year(std::stoi(date.substr(0, 4))),
            std::chrono::month(static_cast<unsigned>(std::stoi(date.substr(5, 2)))),
            std::chrono::day(static_cast<unsigned>(std::stoi(date.substr(8, 2)))));
    }

    const RegistryFiles& files_;
    const std::map<std::string, SitePage> sitePages_;
    std::vector<RegistryProblem> problems_;
};

}  // namespace

std::vector<ContentRulesRow> ContentRulesRows(const RegistryFiles& files) {
    std::vector<ContentRulesRow> rows;
    for (const ContentCheckFile& file : files.rules) {
        for (ContentRulesRow& row : RowsOf(file)) rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<std::string> ContentCheckKeys() {
    std::vector<std::string> keys;
    const std::function<void(const std::vector<Field>&)> add = [&](const std::vector<Field>& fields) {
        for (const Field& field : fields) {
            keys.emplace_back(field.name);
            add(field.fields);
        }
    };
    add(RulesFields());
    add(EvidenceFields());
    return keys;
}

std::vector<RegistryProblem> CheckContentRules(const RegistryFiles& files) {
    return RulesChecker(files).Run();
}

ContentReport ContentReportOf(const RegistryFiles& files) {
    ContentReport report;
    for (const ContentCheckFile& file : files.evidence) {
        EachObject(file.values, "needs_a_person", [&](const Json::JsonObject& entry, int) {
            report.needsAPerson.push_back(file.name + ": " + TextOf(entry, "what") + " | Who: "
                                          + TextOf(entry, "who") + " | How: " + TextOf(entry, "how"));
        });
    }
    const std::map<std::string, SitePage> sitePages = SitePagesOf(files);
    std::set<std::string> withRules;
    for (const ContentRulesRow& row : ContentRulesRows(files)) {
        if (row.profile) continue;
        withRules.insert(row.slug);
        if (const std::string first = TextOf(*row.values, "refresh_first"); !first.empty()) {
            report.recheckFirst.push_back(row.slug + ": " + first);
        }
        std::set<std::string> linked;
        for (const RegistryPage& page : files.pages) {
            if (page.fileSlug != row.slug) continue;
            for (const TextLink& link : FindLinks(page.frontMatter.body)) {
                linked.insert(PlainAddress(link.target));
            }
        }
        for (const std::string& wanted : TextListOf(*row.values, "wants_links")) {
            const std::string address = PlainAddress(wanted);
            if (sitePages.contains(address) && !linked.contains(address)) {
                report.linksNowPossible.push_back(row.slug + ": " + wanted);
            }
        }
    }
    for (const RegistryPage& page : files.pages) {
        if (!withRules.contains(page.fileSlug)) {
            report.pagesWithoutRules.push_back(page.fileSlug + " (" + page.file + ")");
        }
    }
    return report;
}

void PrintContentReport(const ContentReport& report, std::ostream& output) {
    const auto print = [&](std::string_view name, const std::vector<std::string>& lines) {
        output << name << ": " << (lines.empty() ? "none" : std::to_string(lines.size())) << "\n";
        for (const std::string& line : lines) output << "  " << line << "\n";
    };
    print("Needs a person", report.needsAPerson);
    print("Re-check first", report.recheckFirst);
    print("Links waiting for a page that now exists", report.linksNowPossible);
    print("Pages with no rules", report.pagesWithoutRules);
}

}  // namespace Registry
