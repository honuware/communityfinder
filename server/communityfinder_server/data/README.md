# The guide's content files

The guide's first load, as files: listings (JSON) and guide pages (Markdown). Two commands use them.

- `check_registry` reads the files and prints every problem. It needs no database.
- `load_registry` checks them, then adds what isn't in the database yet.

After the first load, rows change in the editors at `/admin/edit/…`, not here. A load never changes or deletes a row that's there; it names each one that differs from its file.

This repo is public. A file holds only what could be published, and no email addresses.

| Folder | What it holds | Loaded? |
|---|---|---|
| `registry/*.json` | Listings, event sources, series, scene links, what was left out, blocked domains | yes |
| `content/{section}/{slug}.md` | Guide pages | yes, as drafts |
| `content_rules/*.json` | What a page or a venue's profile must contain | no, only checked |
| `content_evidence/*.json` | The source and excerpt behind each fact | no, only checked |

Every `.json` in `registry` is read, in name order. Split them however suits the work: a row may name a venue in another file.

## The research rule

1. A row gets a `verified_on` date only if you read a **primary source** that day, and list it in `sources`: the place's own site or social account, its provider, or its own calendar. An own-site page proves it's operating when it shows current hours, or activity from the last 60 days. For a closure, a news report or the business's own announcement.
2. Check every fact you enter (address, web address, cadence, kind) against that source.
3. What you can't confirm goes in `left_out` with the reason, or is entered with the status `unverified` when it clearly exists.
4. Never invent a quote, a price, an hour or a first-person experience. If a site refuses automated reads, use another primary source or say so.

## Listings: `registry/*.json`

Each file is one object holding any of these keys, each a list: `venues`, `organizations`, `places`, `services`, `event_sources`, `series`, `scene_links`, `left_out`, `blocked_domains`. An unknown key, anywhere, is an error.

Leave an optional key out rather than giving it an empty value: the database's default then applies.

**Every row of the first six has:**

| Key | Rule |
|---|---|
| `slug` | Required. Kebab-case (`a-z`, `0-9`, single hyphens), used once in its list across all files. It's the page's address, so it never changes |
| `verified_on` | `YYYY-MM-DD`, not in the future. Required unless `status` is `unverified` |
| `sources` | List of `http(s)` addresses. At least one whenever `verified_on` is set |
| `note` | Required. What the source showed that day, or what couldn't be confirmed. Never loaded |

**The other keys:**

| List | Required | Optional |
|---|---|---|
| `venues` | `name`, `city` | `description`, `address`, `state` (`WA` if left out), `zip`, `url`, `latitude` and `longitude` (both or neither), `neighborhood`, `status`, `volatility_tier`, `profile` |
| a venue's `profile` | none | `crowd_vibe`, `price_band` (`$`, `$$` or `$$$`), `adult`, `closure_note`, `volatility_tier`, `scene_tags`, `links`, `verified_on` (the venue's if left out) |
| `organizations` | `name`, `org_kind` | `description`, `url`, `meeting_cadence_text`, `neighborhood`, `adult`, `status`, `closure_note`, `volatility_tier`, `scene_tags`, `links` |
| `places` | `name`, `place_kind` | `description`, `address_text`, `neighborhood`, `adult`, `status`, `volatility_tier`, `scene_tags`, `links` |
| `services` | `name`, `service_kind` | `description`, `url`, `phone`, `address_text`, `neighborhood`, `is_health`, `status`, `volatility_tier` |
| `event_sources` | `name`, `kind` | `url`, `venue`, `enabled`, `scan_hints`, `volatility_tier`, `notes`, and the feed settings `feed_format`, `include_text`, `exclude_text`, `default_category_slugs`, `default_scene_tag_slugs`, `feed_permission_note` (all text) |
| `series` | `title` | `description`, `cadence_text`, `url`, `video_url`, `venue`, `status`, `volatility_tier`, `categories`, `scene_tags` |
| `scene_links` | `scene`, `label`, `platform`, `url`, `verified_on` | `note` |
| `left_out` | `kind` (one of the first six lists), `slug`, `name`, `reason`, `checked_on` | none |
| `blocked_domains` | `domain` (bare, lower case), `reason` | none |

- **A `profile` gives a venue its guide page**, at `/guide/venues/{slug}`. A venue without one is only somewhere events happen; its slug is used only in these files. An empty `profile` (`{}`) still makes a page.
- **`venue`** is a venue's slug. **`neighborhood`**, **`scene`**, **`scene_tags`** and **`categories`** are slugs from the site's own lists, below.
- **`links`** is a list of objects, each with `label`, `platform` and `url`, shown in the file's order.
- **`adult`, `is_health` and `enabled`** are `true` or `false`, without quotes. `latitude` and `longitude` are numbers. Everything else is text or a list of text.
- **`is_health`** must be `false` for `everyday-service`, and `true` (or left out) for every other kind.
- **A closed** venue with a profile, or a closed organization, needs its `closure_note`.
- **`description`** is at most 600 characters.
- **`description`, `crowd_vibe` and `closure_note` are plain text.** The site shows them as typed, so a Markdown link (`[text](address)`) is refused. Name the page instead.
- **`video_url`** is `https://www.youtube.com/watch?v=…` or `https://vimeo.com/…`.
- **Feed settings** are loaded only when the database has columns for them. Otherwise the load says it left them out.

**Values with a fixed list.** These come from the database's own checks, and `check_registry` names the choices when a value isn't one:

| Key | Values |
|---|---|
| `status` | `open`, `closed`, `moved`, `seasonal`, `unverified` |
| `volatility_tier` (how often to re-check) | `weekly`, `monthly`, `quarterly`, `semiannual`, `annual` |
| `org_kind` | `sports-league`, `chorus-performance`, `club-hobby`, `recovery`, `faith`, `professional`, `community-support`, `social-meetup` |
| `place_kind` | `park-beach`, `landmark`, `historical` |
| `service_kind` | `sti-testing`, `prep`, `hiv-care`, `primary-care`, `mental-health`, `gender-affirming`, `dental`, `everyday-service` |
| an event source's `kind` | `ics_feed`, `venue_site`, `ticketing_org`, `aggregator`, `editorial_monitor`, `submission`, `social` |
| `platform` | `discord`, `bluesky`, `instagram`, `facebook-group`, `meetup`, `website`, `other` |
| a page's `section` | `scenes`, `health`, `services`, `new-to-seattle`, `freeze`, `new-to`, `adult` |

**The site's own lists.** The slugs a new database starts with. `load_registry` checks them again against the database's own:

| List | Slugs |
|---|---|
| neighborhood | `capitol-hill`, `first-hill`, `central-district`, `downtown`, `sodo`, `queen-anne`, `u-district`, `wallingford`, `ballard`, `fremont`, `beacon-hill`, `columbia-city`, `georgetown`, `west-seattle`, `white-center`, `shoreline`, `bellevue`, `kirkland`, `redmond`, `bothell`, `issaquah`, `sammamish`, `burien`, `renton`, `tukwila` |
| scene | `bear`, `leather`, `jock`, `sober`, `elders`, `geek`, `furry`, `bipoc`, `sapphic`, `trans`, `qtpoc` |
| category | `bar`, `drag`, `nightlife`, `music`, `theatre`, `arts`, `pride`, `sports`, `outdoors`, `volunteer`, `protest`, `community` |

**An example:**

```json
{
  "venues": [
    {
      "slug": "example-tavern", "name": "Example Tavern",
      "address": "100 Example St", "city": "Seattle", "zip": "98122",
      "url": "https://example.org/tavern", "neighborhood": "capitol-hill",
      "verified_on": "2026-12-22", "sources": ["https://example.org/tavern"],
      "note": "Home page lists hours and a 12/19 event.",
      "profile": {
        "crowd_vibe": "A bear bar with a patio.", "price_band": "$$",
        "scene_tags": ["bear"],
        "links": [{ "label": "Example Tavern on Instagram", "platform": "instagram", "url": "https://instagram.com/example" }]
      }
    }
  ],
  "left_out": [
    { "kind": "venues", "slug": "example-gone", "name": "Example Gone", "reason": "No source found", "checked_on": "2026-12-22" }
  ]
}
```

## Pages: `content/{section}/{slug}.md`

Front matter between two `---` lines, then the body in Markdown. The folder and the file name must match `section` and `slug`.

| Key | Rule |
|---|---|
| `title`, `slug`, `section` | Required |
| `verified_on` | Required. As for a listing |
| `sources` | Required, at least one. Never stored: a curator reading the draft finds them here |
| `adult` | `true` or `false`; `false` if left out. Must be `true` in the `adult` section |
| `volatility_tier` | If left out: `adult` pages monthly, `health` semiannual, the rest annual |
| `scene_tags` | None if left out |
| `note` | Never stored |

There is no key that publishes a page. It loads as a draft; a curator reads it at `/admin/edit/guide-pages`, unchecks **Draft** and sets **Goes public**.

The front matter is a small part of YAML:

- `key: value`, plain or in double quotes. Use quotes when the value has `: `, ` #`, a quote or a bracket in it. Inside them, write `\"` and `\\`.
- `true` or `false`.
- A list, as `[a, b]`, or under the key with each item on its own line after two spaces, a hyphen and a space.
- A whole line starting with `#` is a comment.

Anything else is an error with its line number.

**An example** (`content/freeze/beat-the-freeze.md`):

```markdown
---
title: "Beating the Seattle Freeze"
slug: beat-the-freeze
section: freeze
adult: false
volatility_tier: annual
scene_tags: []
verified_on: 2026-12-22
sources:
  - https://example.org/study
---

Pick one thing and show up three times.
```

## What a page must contain: `content_rules/{item}.json`

One file for each piece of work, so two never edit the same one. It holds `pages`, `profiles` or both, each a list of rows. A page or profile with a row must keep every rule below, and needs an evidence file. A page with no row isn't held to them; `check_registry` lists it.

| Key | On | The rule |
|---|---|---|
| `slug` | both | Required. The page's slug, or the venue's (it must have a `profile`). One row each, across all files |
| `words` | both | Required: `{ "min": 300, "max": 700 }`. Headings, link addresses and front matter aren't counted. A profile's words are its `crowd_vibe` and `closure_note` together |
| `section`, `adult`, `volatility_tier`, `scene_tags` | pages | The page's own must be the same, in any order for the tags. `[]` means no tags |
| `headings` | pages | Each is a heading on the page, word for word, in this order. Others may come between |
| `must_say`, `must_not_say` | both | Whole words in the text. Upper and lower case count as the same |
| `must_link` | pages | Each is linked. An address with no path (`https://app.leg.wa.gov`) means any page of that site |
| `must_not_link` | pages | None is linked, nor anything under it: `/guide/` means every guide page. A page or listing named here must exist |
| `wants_links` | pages | Addresses on this site to link once they exist, such as `/guide/pages/new-to-sober`. `check_registry` says when one does |
| `allow_words` | pages | Banned words (below) this page has a reason to use |
| `not_a_bar` | pages | For the page that lists every bar: venues it leaves out, as `{ "slug": "…", "reason": "…" }` |
| `refresh_first` | pages | Text: what to check first when the page is re-verified |
| `short_because` | profiles | Text: why the sources don't support `words.min`. Only `max` then holds |

Every page and profile with a row also keeps these. A problem's message starts with the name in the first column:

| Name | The rule |
|---|---|
| `allow_words` | It doesn't say newest, recently, currently, best, notorious, vibrant, "hidden gem", "must-visit" or iconic, unless the row's `allow_words` lists the word. A page's title counts |
| `date` | A paragraph, list item or table row with a dollar amount, a percentage or a clock time (`9 PM`, `noon`, `half past nine`) has a date: `January 2027`, `1/2027` or `1/15/2027`. The date can instead be in the paragraph or heading right above its list, in the item it's nested in, or in its table's heading row |
| `images`, `html` | It has neither |
| `links` | Each is written `[text](address)`, and an outside address starts with `https://` or `http://` |
| `adult` | If it isn't 18+, it links to no 18+ page or listing. It may link `/guide/sections/adult`, in a paragraph with no other link |

## The facts behind it: `content_evidence/{slug}.json`

One file for each page with a rules row, and `venue-{slug}.json` for a profile with one. The checker never opens a web address: it goes by the excerpt.

| Key | Rule |
|---|---|
| `claims` | Required, at least one. Each has all four keys below |
| `text` | The words as they stand in the page's body, or in `crowd_vibe` or `closure_note`. They must be within one paragraph, list item or table row |
| `source` | Where you read it. One of the page's or the venue's own `sources` |
| `read_on` | The day you read it, `YYYY-MM-DD` |
| `excerpt` | What the source says, 1 to 40 words. This repo is public, and the text is someone else's |
| `needs_a_person` | What only a person can confirm. Each has `what`, `who` and `how` |

- Every paragraph, list item or table row with a dollar amount, a percentage, a clock time, a phone number or a year holds the `text` of at least one claim. A four-digit number that looks like a year (`2014 E Pike St`) counts as one. So does a short phone number: `555-0100`, a help line's three digits (`988`, `911`, `211`) wherever they stand, and any number the text says to call or text (`text HOME to 741741`).
- `verified_on` is the latest `read_on`, and no `read_on` is more than 14 days before it.

An unknown key in either folder is an error.

**An example** (`content_rules/example.json`, then `content_evidence/beat-the-freeze.json`):

```json
{
  "pages": [
    {
      "slug": "beat-the-freeze", "section": "freeze", "adult": false,
      "volatility_tier": "annual", "scene_tags": [], "words": { "min": 5, "max": 900 },
      "must_say": ["three times"], "must_not_link": ["/guide/sections/adult"],
      "wants_links": ["/guide/pages/first-90-days"], "refresh_first": "The study's address"
    }
  ]
}
```

```json
{
  "claims": [
    {
      "text": "show up three times", "source": "https://example.org/study",
      "read_on": "2026-12-22", "excerpt": "Regulars came at least three times."
    }
  ],
  "needs_a_person": [
    { "what": "Is the group still meeting?", "who": "A curator", "how": "Go to one" }
  ]
}
```

## Links

In a page's body, a link to the site itself must go somewhere:

- `/guide/venues/{slug}` (a venue with a profile), `/guide/orgs/{slug}`, `/guide/places/{slug}`, `/guide/pages/{slug}` and `/events/series/{slug}` must name a row or page in these files.
- `/guide/scenes/{slug}`, `/guide/neighborhoods/{slug}` and `/guide/sections/{section}` must name a real one.
- These are fine as they are: `/`, `/events`, `/events/calendar`, `/events/series`, `/events/submit`, `/guide`, `/guide/venues`, `/guide/orgs`, `/guide/services`, `/guide/neighborhoods`, `/guide/graveyard`, `/guide/onramp`, `/tips`.

A `?query` or `#heading` after any of them is allowed. If the page you want to link isn't written yet, leave the link out and list its address in the page's `wants_links`; whoever writes that page adds the link.

Nothing may link to a domain in `blocked_domains`, or one under it. A `note` or a `reason` may name one, without `https://`.

## The commands

The build copies this folder beside the programs, so build after an edit.

```bash
communityfinder_database_helper --check_registry=            # the copy beside the program
communityfinder_database_helper --check_registry=<folder>    # any folder that holds a registry folder
communityfinder_database_helper --load_registry=             # check, then load
```

`--load_registry` can follow the flags that make or migrate a database in the same run, but not `--populate_sample_data`: the sample shares slugs with real pages, so a database that holds it is refused. In a slot, use the test helper: `--command=check_registry` and `--command=load_registry`, each with an optional `--folder=`.

Both exit 0 when all is well (a load that finds every row already there included), and 1 for any problem. A load is all or nothing.

After any problems, `check_registry` prints four lists for a person, none of which changes its exit code: **Needs a person**, **Re-check first**, **Links waiting for a page that now exists**, and **Pages with no rules**.

A problem's line says where it is: `registry/venues.json venues[3] example-tavern: …` is the fourth row of `venues` in that file (the first is `[0]`), and `content/freeze/x.md:7: …` is line 7.

How a load decides a row is already there:

| Row | Already there when |
|---|---|
| Venue with a profile | A guide page has its slug. Otherwise a venue with the same name and city keeps its row, and gains the profile if it has none |
| Venue without a profile | A venue has the same name and city |
| Organization, place, service, series, page | Its slug is used |
| Event source | A source has the same name, switched on or off |
| Scene link | The scene has a link with the same address |

Upper and lower case count as the same in names and cities. A listing someone deleted in the editors comes back on the next load: close it instead, or delete it here too.
