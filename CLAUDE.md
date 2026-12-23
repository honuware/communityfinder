# CLAUDE.md — CommunityFinder

Guidance for Claude Code in this repository. CommunityFinder is a community events
site built as the **second consumer** of the honuware server components
(github.com/honuware/server_components) and the `@honuware/ui` Angular library. The
backend is C++ (Crow + PostgreSQL); the client is Angular.

## Planning documents live in the vault, not here

The plan is `C:\Users\mason\Documents\Obsidian\CommunityFinder\Claude\Setting up the project.md`
(and siblings in that folder). Do **not** create or edit plans under `.claude/plans`
or in this repo — update that vault document. Read it for context; put open
questions in its Open Questions section rather than blocking on them.

## Division of labor (co-development with honuware)

- **Claude** runs all C++ builds/tests in the Linux docker client
  (`server/docker/build_and_test.sh`) as the per-change gate, and does read-only
  git only. When honuware changes in the same slice, build against a local
  honuware tree via `-DFETCHCONTENT_SOURCE_DIR_HONUWARE` (env `HONUWARE_SRC_DIR`).
- **Mason** does Windows/VS spot-checks and **all git writes** (commits, pushes,
  the honuware re-pin).
- honuware is consumed at a pinned SHA in
  `server/communityfinder_server/CMakeLists.txt` (`FetchContent … GIT_TAG`). At a
  cross-repo bump-point: Mason pushes honuware → Claude re-pins + verifies the
  pinned build (fresh clone, no override) → Mason commits.

## Git in a stream (agentic streams, plan D6)

This repo's own folder keeps the rule above. In a **slot's worktree** (`C:\Users\mason\wt\<short>\<slot>`, the folder with a `stream.json`), Claude may:
- work on branches named `claude/<project>/<item>` (named by the kernel when it dispatches the item), committing as each step lands;
- rebase a `claude/...` branch onto `master` (or the branch it's stacked on) and rerun its gates;
- merge it into `master` only after you tick `signed_off` in the work item's note, rerun the gates on the merged tree, then fast-forward your checkout (`--ff-only`, never over uncommitted work);
- delete a `claude/...` branch once it has merged.

**After sign-off, the kernel pushes `master`** (plan OQ-27: `wst submitMerge`, never forced); that push starts CI as yours does. Never, from a stream session: push to any remote, force-push, merge without sign-off, or touch a branch that isn't `claude/...` (other than merging into `master`).

## In a slot

A slot runs the site beside your own checkout, on the ports and the `stream_*` database in its
`stream.json`. `S` below is `node --no-warnings --experimental-strip-types
C:\Users\mason\source\repos\workstation_tools\streams\slot-server.mts`, and each takes the slot's
folder after the command.

- **The database:** `S database <slot>` builds the programs, makes a blank `stream_*` database, fills
  it with the database helper's `--install_schema`, and sends its mail to the slot's Mailpit (the
  test helper's `set_secret`). Never `--recreate_database` in a slot: it's for your own database.
- **The server:** `S start <slot>`; `S stop <slot>` when you're done.
- **The sample data** (the events and the guide; without it the site is empty):
  `S helper <slot> --command=populate_sample_data`. Safe to repeat. The command works on any
  `stream_*` database; elsewhere it needs `HONUWARE_ALLOW_DESTRUCTIVE=1`.
- **The UI:** `npm run serve:stream` in `ui`: `ng serve -c development` on the slot's port, against the
  slot's server. A `stream.json` with a missing or bad port stops it; it never uses your own server.
  With no `stream.json` it's 4201 and 18081. `npm run test:tools` tests this (`ui/tools/`).
- **The walkthrough script** is `walkthrough.mjs` in the Agent Work vault's `media\<item>\`, not in
  this repo. It loads Playwright from `ui/node_modules/playwright/index.mjs`. Any Playwright spec that
  does belong here goes in `ui/e2e/`: `ng test` only picks up specs under `ui/src`.

## Registry and content files

The guide's listings and pages are files in `server/communityfinder_server/data`, checked and
loaded by `check_registry` and `load_registry` (database helper flags, and test helper commands for
a slot). `data/README.md` is the format, the research rule and the commands: read it before writing
one. Later phases may add keys, never change one: the parser's one table of keys is `ArrayRules()`
in `business_logic/registry/registry_files.cpp`, and a test holds the README to it. A bad file fails
the gate (`RegistryDataTest`). A load only adds, and pages arrive as drafts.

What a page must contain, and the excerpt behind each fact on it, are files too (`content_rules` and
`content_evidence` in the same folder), so a new page needs no C++. `check_registry` and
`ContentPagesTest` hold every page to them; neither folder is ever loaded.

## Architecture — layering is law

App runtime layering, high→low: **endpoints → business_logic → table_helpers →
db_schema**, all resting on the honuware component DAG (**foundation → data →
services → platform**, with `square` / `scheduler` as side branches). App targets
may link honuware targets; honuware never links app code. An app-superset
`honuware_layering.cmake` enforces it at configure time — an upward/sideways edge
fails the build.

- **Endpoints are thin**: validate + authorize + delegate to business_logic. No
  SQL in endpoints. Pass data across boundaries as `KeyValueTable` / `Json::Value`.
- **db_schema** = table DDL + column-name constants; **table_helpers** = typed CRUD
  wrappers; **business_logic** = the domain layer.

## The volatile endpoint-anchor convention (READ THIS)

Endpoints self-register at file scope via `RoutingBase`. In a static library an
object file is linked only to resolve an undefined symbol, so at `-O2` a
self-registering translation unit is **dead-stripped and every route 404s in
Release** unless it is anchored. Anchor each app endpoint TU in
`RegisterAllEndpoints()` (`endpoints/web_app.cpp`) through a
`static AnchorFunc volatile anchor = reinterpret_cast<AnchorFunc>(&Endpoints::X)`.
A plain (non-`volatile`) unused pointer is NOT enough — the optimizer removes it.
The docker gate's test-count floor exists to catch a broken anchor (routes/tests
silently vanishing while the exit code stays 0).

## Testing conventions (honuware harness)

- **No test fixtures.** Each test is self-contained; set up dependencies at the top
  of the test function. No `class XxxTest : public ::testing::Test`.
- **Tables are pre-created** by `GlobalDatabaseTestSupport` at startup from the
  composed `DatabaseInfo`; each test runs in a transaction aborted at the end.
  Tests do NOT create tables. **The harness does NOT run `create_database`'s seed**
  (it builds the schema from `MakeDatabaseInfo`). The app's DDL list + seed live in
  `business_logic/create_app_tables.cpp` (not the database_helper exe) precisely so
  `create_app_tables_test.cpp` can run them in a test transaction (after
  `PopulateFrameworkTables`, as the live seed does — app permission grants look up
  the framework's Administrator role by name) — but still
  confirm DDL/seed changes with a live `--recreate_database`. A new app table
  touches three places: `MakeAppTables`, `AppTableCreationOrder`, `PopulateAppTables`.
- **`ThreadPool::Shutdown()` before the next DB read.** After `handle_full()`
  returns, endpoints' async writes re-enter the test's libpqxx connection, which is
  not thread-safe. Call `Shutdown()` before the first DB-touching assertion.
- **Don't assume collection order** — find rows by a unique identifier, not index.
- **A constraint violation aborts the test transaction** — make the `EXPECT_THROW`
  the test's last statement. **`now_us()` is the wall clock** (`clock_timestamp()`,
  not the transaction start): a stamp is `>=` a `now_us()` read earlier, never
  `==`. A fast insert-then-update can land in the same microsecond, so to prove an
  `Update*` bumps `updated_us`, insert the row with `updated_us = 0`.
- **Add a test when you add a method.** App test sources are self-registering
  `TEST()`s in the `communityfinder_test_cases` bag, beside their sources.

## Windows / Crow gotcha

Use the **PascalCase** `crow::HTTPMethod` aliases — `Post`, `Get`, `Put`, `Patch`,
`Delete`, `Head`, `Options` — never SCREAMING_CASE. `winnt.h` `#define DELETE`
makes Crow drop the entire SCREAMING_CASE half of the enum once `<windows.h>` is
pulled in (libpqxx does so transitively), so `POST`/`GET`/… all vanish too.

## Common C++ API pitfalls (honuware)

- `Json::Value` (`util/json_value.h`) wraps crow::json: read with
  `value.Get<int64_t>()` / `Get<std::string>()` / `Get<bool>()`, arrays via
  `.GetArray()`. Build objects with `Json::Value(Json::JsonObject{{"k", v}})`.
  There is no `GetInt64()`, `ArraySize()`, or `Json::Value::Object(...)`.
- `ErrorResponse` (`util/error_response.h`): `BadRequest` (400),
  `NotAuthenticated` (401), `NotAuthorized` (403), `NotFound` (404),
  `ValidationError` (400), `InternalError` (500). There is no `ServerError`.
- Read the actual honuware header before using an API; don't assume naming.

## String / email formatting

- Use `FormatString` with `{placeholder}` constants (`util/types.h`), not
  line-by-line stream building. Wrap generated email HTML with `NormalizeCrLf(...)`
  — mailio requires `\r\n` and rejects the bare `\n` in raw string literals.
- Resolve a mail From-address via `::Mail::LoadSenderAddress(secrets, txn)` (leading
  `::Mail::` — nested namespaces can shadow it). Its brand values come from this
  app's secret defaults (`app_secret_values.*`), not honuware.

## Common Commands

The backend in Linux containers, `wst dev` (workstation_tools): from your own checkout, never a
slot (the stream guard refuses it). Each prints the docker command it runs; build/db/test/helper
go through the build queue at priority 1. `wst dev` alone lists them all.

```bash
wst dev communityfinder build                  # every program, in the volume communityfinder-linux-build-dev
wst dev communityfinder db                     # --recreate_database, then --populate_sample_data, on your local database
wst dev communityfinder test RouteCensus*      # the unit tests; the filter is optional
wst dev communityfinder helper --command=...   # the test helper, with what you pass
wst dev communityfinder server                 # in the background on 18081; ng serve's proxy reaches it as usual
wst dev communityfinder stop | logs [--follow]
wst dev communityfinder build --local-honuware # against ..\server_components, in its own volume
```

## Environment variables

- `HONUWARE_DB_HOST` / `_PORT` / `_USER` / `_PASSWORD` / `_SSLMODE` — Postgres
  connection (defaults host `postgresql`, user/pass `docker`/`docker`, port 5432 on
  Linux; the shared dev container lives on the `knotty-net` docker network, host
  port 5432).
- `HONUWARE_SECRET_KEY` — at-rest `config_secrets` key (non-prod falls back to a
  fixed dev key).
- `HONUWARE_ALLOW_DESTRUCTIVE=1` — gates `--recreate_database`.
- `PORT` — the server's listen port (default 18081).
- `HONUWARE_BIND_ADDRESS` — the address the server listens on (`main.cpp` via
  honuware's `Util::ReadBindAddress`). Unset or empty → `0.0.0.0`, every address.
  `127.0.0.1` listens on this machine only and never raises the Windows Firewall
  prompt (remembered per program file, so every worktree's build asks again);
  agentic streams set it. A value that isn't an IP address stops the server at
  startup.
- `HONUWARE_TEST_CLOCK` — **testing and walkthroughs only.** An ISO-8601 time with
  a zone (`2027-03-14T01:59:00-08:00`, `…Z`); the clock starts there when the
  program starts and runs forward (every program's `main.cpp` via honuware's
  `Util::StartClockFromEnvironment`). C++ reads it through `Util::NowUs()`, SQL
  through `now_us()` (each connection carries the offset as the
  `honuware.clock_offset_us` setting). Set the same value on every program. A
  malformed value stops the program at startup; in production mode a set value
  stops the server (`ServerConfig::ValidateProdEnvironment`). Unset → the real
  clock; log timestamps always stay on it. Tests use `ScopedTestClock` instead.
- `SCHEDULER_SERVICE_ACCOUNT_PASSWORD` — the scheduler service account password.
- `HONUWARE_SRC_DIR` → `-DFETCHCONTENT_SOURCE_DIR_HONUWARE` for local co-dev.
- App databases: `communityfinder` (prod/dev); tests use a **platform-qualified**
  name — `test_communityfinder_windows` / `test_communityfinder_linux`. The test
  main supplies the base name `test_communityfinder` and honuware's harness
  appends a compile-time token (honuware Phase 10.2), so a Windows run and a Linux
  gate can run concurrently. The old unsuffixed `test_communityfinder` is orphaned.
- App ports: server **18081**, `ng serve` **4201**.

## Naming

Full descriptive names, not abbreviations. `snake_case` files, `camelCase`
variables, `PascalCase` classes/functions. File names match the primary class they
contain.
