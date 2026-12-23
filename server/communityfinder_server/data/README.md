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
- **`venue`** is a venue's slug. **`neighborhood`**, **`scene`**, **`scene_tags`** and **`categories`** are slugs from the site's own lists (`src/business_logic/seeded_vocabulary.cpp`).
- **`links`** is a list of objects, each with `label`, `platform` and `url`, shown in the file's order.
- **`adult`, `is_health` and `enabled`** are `true` or `false`, without quotes. `latitude` and `longitude` are numbers. Everything else is text or a list of text.
- **`is_health`** must be `false` for `everyday-service`, and `true` (or left out) for every other kind.
- **A closed** venue with a profile, or a closed organization, needs its `closure_note`.
- **`description`** is at most 600 characters.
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

## Links

In a page's body, a `description` or a `crowd_vibe`, a link to the site itself must go somewhere:

- `/guide/venues/{slug}` (a venue with a profile), `/guide/orgs/{slug}`, `/guide/places/{slug}`, `/guide/pages/{slug}` and `/events/series/{slug}` must name a row or page in these files.
- `/guide/scenes/{slug}`, `/guide/neighborhoods/{slug}` and `/guide/sections/{section}` must name a real one.
- These are fine as they are: `/`, `/events`, `/events/calendar`, `/events/series`, `/events/submit`, `/guide`, `/guide/venues`, `/guide/orgs`, `/guide/services`, `/guide/neighborhoods`, `/guide/graveyard`, `/guide/onramp`, `/tips`.

A `?query` or `#heading` after any of them is allowed. If the page you want to link isn't written yet, leave the link out; whoever writes that page adds it.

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
