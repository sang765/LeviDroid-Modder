# AGENTS.md

Guidance for AI coding agents (and humans) working in this repository. CI
enforces several of these rules mechanically — read this before changing
anything.

## What this repo is

LeviLauncher Modder (`sang765/LeviDroid-Modder`, Gradle root project
`levilauncher`) — an Android launcher for licensed Minecraft: Bedrock Edition
players: import a game APK and run it without installing, load native `.so`
mods, manage versions / worlds / resource packs, Xbox friends, Discord RPC.

It is an independent fork of [LiteLDev/LeviLauncher-Android](https://github.com/LiteLDev/LeviLauncher-Android):

- Remotes: `origin` = this fork, `upstream` = LiteLDev. Upstream is merged
  selectively ("strategy ours"); never push to `upstream`.
- Default branch: `dev`. Work happens on `fix/*` / `feat/*` branches. Releases
  are `v*` tags on `main`.

## Repo map

| Path | What it is |
|---|---|
| `app/` | The launcher (Kotlin, some Java; ViewBinding + Compose). `core/` = logic (`minecraft`, `packages`, `play`, `versions`, `auth`, `xbox`, `discord`, `curseforge`, `news`, `crash`, …), `ui/` = screens & dialogs, plus `util/`, `settings/`, `preloader/`. |
| `minecraft/` | Java stub of the game's Java side (namespace `com.mojang.minecraftpe`): the Java/JNI contract the launcher and native mods rely on. Do not reshape casually. |
| `pojav_controls/` | Virtual on-screen controls (Java). |
| `app/src/main/cpp/` | Native code. CMake root builds `preloader` (mod loader — git submodule), `libHttpClient` (submodule), `worldtools` (level/NBT editing, vendored leveldb / zstd / snappy / nbt), `loghook`. |
| `app/src/main/jniLibs/` | Prebuilt closed third-party `.so` files (`libgxcore.so`, `libPlayFabMultiplayer.so`, Discord/MAE stubs). Never rebuild or hand-edit. |
| `e2e/` | End-to-end launch test on a device/emulator with a placeholder game (opt-in module, `-Plevi.e2e=true`). See `e2e/README.md`. |
| `resources/launcher/` | `changelog.json` + `news.json` — release notes & in-app news, validated by CI. |
| `resources/preloader/` | Preloader signature rules source. |
| `scripts/` | CI guards, release-notes generation, locale normalization, closed-SDK stub generators. |
| `examples/` | Native mod examples (`full-cpp-mod`, `mod-menu-api`) — reference for the preload-native mod API. |
| `docs/arm32-arm64-bridge.md` | Native ABI bridge design between armeabi-v7a and arm64-v8a LeviLamina mods. |

## Environment

- JDK 21, Android SDK (compileSdk 36, build-tools 35.0.0), NDK r28c, CMake >= 3.22,
  Xmake 2.9.9 (CI toolchain). AGP 8.13.2 / Kotlin 2.3.0 via `gradle/libs.versions.toml`.
  minSdk 28, targetSdk 35, Java 21 toolchain.
- Clone with submodules:

```bash
git clone --recursive https://github.com/sang765/LeviDroid-Modder.git
# existing checkout: git submodule update --init --recursive
```

Required local files — never commit them (already in `.gitignore`):

- `app/google-services.json` — any valid-shaped file builds; CI writes a placeholder.
- `local.properties` — `sdk.dir`, plus optional keys:
  - `curseforge.api_key=...` — CurseForge browsing (builds without it just hide the UI).
  - `dev.skip_play_store_check=true` — debug-only escape for emulators without Play.
- `discord.properties` (or gradle props): `discord.application_id`,
  `discord.client_id`, `discord.large_image`. `0` disables the integration.
- `levi.gxcoreBundle=<path>` (or `LEVI_GXCORE_BUNDLE`) swaps in a different packed
  `libgxcore.so`; by default the in-tree prebuilt ships.

## Build & test

```bash
./gradlew assembleDebug                     # also assembleBeta / assembleRelease (unsigned)
./gradlew :app:testDebugUnitTest            # unit tests (app/src/test)
python e2e/run_e2e.py [--version 1.26.70.1] [--serial <id>]   # device/emulator, arm64
```

**Low-RAM machines — never build locally.** Before any local Gradle build,
check available memory (`free -h`, read the `available` column). If it is below
~6 GiB, the machine is too low-RAM for this build, which requests a 4 GiB heap
(`org.gradle.jvmargs=-Xmx4096m`) and spawns native toolchains. Do NOT run
Gradle, `make`, `xmake`, or any other locally-built artifact on such a machine —
do not "just try" a smaller variant, and do not stop the daemon and retry.
Instead:

1. Stop here on the machine.
2. Create a new branch (`fix/<name>` or `feat/<name>`), commit, push it to
   `origin`, and open a pull request so CI builds it, or
   ask the user to push and open the PR.
3. Report that local verification was skipped for low RAM, then watch CI in
   the background (see Watch CI; code-affecting changes only).

This is a hard rule, not a suggestion: a local build attempt on a low-RAM
machine can OOM-kill the build, gradle daemon, and the shell. RAM only gates
the *build*, never the edit — committing and pushing are fine on any machine.

- ABI splits: `arm64-v8a`, `armeabi-v7a`, plus `universal`. All splits share one
  versionCode; `versionName` comes from the latest `v*` git tag, `versionCode`
  from a timestamp — the version lives only in tags.
- The launcher itself ships arm64-v8a; arm32 (armeabi-v7a) game profiles run on
  the APK's own SDK stack — don't assume the launcher ABI equals the game ABI.
- If the Android toolchain is unavailable, at minimum run the Python guards
  below and keep the diff small and reviewable.

## Hard rules (CI-enforced)

1. **No new comments in code.** `scripts/check_no_new_comments.py` fails the
   build if a fork commit adds any line starting with `//`, `/*`, `*`, or `*/`
   to `.java/.kt/.kts/.cpp/.cc/.c/.h/.hpp/.py/.sh` files. Existing comments
   stay; do not add new ones — not even "helpful" ones, KDoc, or license
   headers. Put the explanation in the commit message or in docs instead
   (`.md`, JSON, YAML, XML, and `.gradle` files are not affected).
2. **No AI-authorship markers in commit messages.** "co-authored-by:",
   "generated by", "ai-assisted", "ai generated" (case-insensitive) all fail
   CI. A human `Signed-off-by:` trailer is fine and matches history.
3. **Conventional Commits** with an optional scope: `feat:`, `fix(native):`,
   `chore(ci):`, `docs(readme):`, `i18n(vi):`, `refactor(play):` — see
   `git log`. Small, focused commits; one feature or one bug fix each; the
   body explains the *why*.
4. **No secrets.** No API keys, tokens, `local.properties`, keystores, or
   `google-services.json` in commits.
5. **Behavior change => docs update.** Update `README*.md` and this file when a
   user-visible feature or flow changes (PR template checklist).

6. **No local builds on low-RAM machines.** Check `free -h` first; below ~6 GiB available RAM, do not start Gradle or any local build tool — push the branch and let CI build instead (see Build & test).

7. **Watch CI in the background — never poll.** After a push that triggers CI, start one background `gh run watch <run-id> --exit-status` and wait for the harness completion notification. Absolutely no repeated `gh run list` / `gh pr checks` polling (see Watch CI). Do not watch CI at all for non-code changes (docs, screenshots, Actions/workflow files, ...) or for runs unrelated to your change (see Watch CI point 5).

8. **Handle reviews after CI is green.** Verify every review comment against the code — never assume the reviewer is 100% right. Correct: fix, reply, resolve. Wrong: reply with the concrete error and evidence, then resolve. Never ignore a thread or resolve one silently (see Pull requests).

Fast offline checks before every push:

```bash
python3 scripts/validate_release_content.py
BASE_REF=dev python3 scripts/check_no_new_comments.py
```

Docs-only PRs skip the Gradle build (`paths-ignore: **/*.md`), but the rules
above still apply to any commit you author.

## Pull requests

Every pull request must have, at creation time:

- **Assignee = the author.** Assign yourself (`gh pr edit <number>
  --add-assignee @me`, or the Assignees sidebar) so ownership is explicit.
- **At least one fitting label.** Pick from the existing repo labels:

  | Label | Use for |
  |---|---|
  | `bug` + `launcher bug` / `game bug` / `native loader bug` | Fixes; add the area label that matches |
  | `enhancement` | New features |
  | `documentation` | Docs-only changes |
  | `crash` / `performance` / `regression` / `compatibility` / `ui` / `accessibility` | Add when they describe the change |
  | `priority: high` | Only when the maintainer flags it |

- **No fitting label? Create one** instead of mislabeling:
  `gh label create "<name>" --description "<one line>" --color <hex>`
  (requires repo write access; without it, ask the user to create the label).

A PR missing an assignee or a label is incomplete — do not mark it ready for
review until both are set.

### Reviews: after CI is green

Once every required check on the PR is green (background watch, no
polling — see Watch CI), process its review comments:

1. Fetch the unresolved review threads **once**:

```bash
gh pr view <number> --json reviews,comments
gh api graphql -f query='query($o:String!,$r:String!,$n:Int!){repository(owner:$o,name:$r){pullRequest(number:$n){reviewThreads(first:100){nodes{id,isResolved,comments(first:20){nodes{databaseId,path,line,body,author{login}}}}}}}}' -F o=<owner> -F r=<repo> -F n=<number>
```

   - CI red or still pending: fix the build / wait for CI first — do not
     process reviews against a broken or unverified head.
   - No checks at all (docs-only PR, `paths-ignore`): CI is N/A; proceed
     the same way without a watch.
2. **Verify each comment independently.** Reviewers are not assumed
   correct: re-read the cited code, check the actual behavior, and weigh
   CI logs, tests, and docs before acting.
3. **Review is correct** (or partly correct):
   - Make the fix as a small conventional commit (all hard rules above
     still apply; low-RAM machines push and let CI build).
   - Reply **in the thread** stating what changed, with the commit:
     `gh api repos/<owner>/<repo>/pulls/<number>/comments/<comment-id>/replies -X POST -f body='...'`
   - If the fix is a code change, the PR gets a new CI run: watch it in
     the background and only resolve the thread once that run is green.
   - Resolve the thread:
     `gh api graphql -f query='mutation($id:ID!){resolveReviewThread(input:{threadId:$id}){thread{isResolved}}}' -f id=<threadId>`
4. **Review is wrong:** change no code. Reply in the thread pointing out
   the specific error with evidence (file/line, actual behavior, test or
   log reference — not just disagreement), then resolve the thread the
   same way. Partly-wrong reviews: fix the valid part, rebut the rest with
   evidence, then resolve.
5. **Never** ignore a thread, resolve one without a reply, or
   batch-resolve unverified comments. If the evidence is inconclusive,
   reply asking for clarification, leave the thread open, and report it
   to the user. Plain PR conversation comments are not threads and cannot
   be resolved — answer them with `gh pr comment <number> --body '...'`.
6. When fixes were pushed, post one short summary comment on the PR
   listing the handled threads and commits (skip it when nothing changed).

## Watch CI (background, never poll)

After pushing a branch or PR that should trigger CI, verify the result by
watching the run — in the background, exactly once:

1. If the run ID is unknown, look it up **once**:
   `gh run list --branch <branch> --limit 1 --json databaseId,url,status`.
2. If the harness supports running commands in the background with a
   completion notification, start exactly one watch in the background and
   end your turn instead of waiting in a loop:

```bash
gh run watch <run-id> --exit-status   # run_in_background: true
```

   When the watch finishes, the harness notifies the agent automatically.
   Collect the output **once**, then report pass/fail and the run URL. On
   failure, fetch the failed-step logs **once**:
   `gh run view <run-id> --log-failed`.
3. **Absolutely no polling.** Never repeatedly re-check CI status: no loops
   of `gh run list` / `gh run view` / `gh pr checks`, no `sleep` followed by
   another status check, no refresh-until-done cycles. The single
   `gh run watch` process may refresh internally — the agent must not add
   its own polling on top of it.
4. If the harness has no background execution, run one single foreground
   `gh run watch <run-id> --exit-status` and wait for it once. If it cannot
   finish within the tool timeout, report the run URL and stop — do not fall
   back to polling.
5. **Only watch CI that actually verifies your change.** Do not start a
   watch at all — no run lookup, no background job — when the push/PR does
   not affect code or the build, or when the run is unrelated to it:
   - docs and plain text: `*.md`, `docs/**`, README translations,
     `LICENSE` / `NOTICE` files;
   - screenshots and images: `docs/screenshots/**`, image files;
   - repo meta and Actions config: `.github/workflows/**`,
     `.github/ISSUE_TEMPLATE/**`, `.github/pull_request_template.md`;
   - reference-only code not built by CI: `examples/**`;
   - any run whose head SHA / branch is not the change you just pushed
     (another branch, an upstream sync, someone else's run).

   For these, report once "CI not watched: no code/build impact" and stop.
   Docs-only pushes already start no run (`paths-ignore: **/*.md`);
   workflow-only changes may trigger a build, but watching it proves
   nothing about app code.

## Conventions

- Launcher code is Kotlin; `minecraft/` and `pojav_controls/` are Java. Follow
  the surrounding style, 4-space indent, keep changes minimal and consistent.
  Prefer clear names over comments (rule 1).
- An armeabi-v7a process cannot `dlopen` arm64-v8a ELFs. Classify mod `.so`
  files before `System.load` and route arm64 LeviLamina mods through the native
  bridge (`docs/arm32-arm64-bridge.md`) or the arm64-v8a launcher; pure 32-bit
  CPUs cannot execute arm64 code.
- Strings: `app/src/main/res/values/strings.xml` (English) is the source of
  truth; the ~28 `values-*/` locales are managed through Weblate — don't
  hand-edit other languages except for mechanical fixes.
  `scripts/normalize_locale_dirs.py` keeps the layout consistent.
- **Vietnamese (`values-vi/`) translation style**: casual, witty, Northern
  Vietnamese speech — playful and colloquial, like a chat with a friend from
  Hanoi/the North, not stiff literary Vietnamese. Keep terms users know
  (Minecraft, Mod, APK, Xbox, Play Store, CurseForge, Discord, Wi-Fi, ...)
  and avoid over-translating UI/product names. Interjections and playful
  phrasing are welcome in casual UI text ("Tày rồi", "Ngon", "Hay", "Tốt
  rồi", "Quẩy đê", "Ôi không", "Vãi", "Vã òn", ...) where the meaning stays
  clear and the screen stays short; keep destructive confirmations, errors
  that need action, and legal/permission text understandable at first read
  even while keeping the tone warm. Match the approximate length of the
  English source so layouts don't break, preserve `%s` / `%d` placeholders
  and XML escaping, and don't change the meaning — tone is on top of
  accuracy, not instead of it.
- Do not touch without an explicit decision: `app/src/main/cpp/worldtools/vendor/`
  (vendored upstreams), both git submodules (pin upstream changes in a separate
  `chore(submodule)` commit), prebuilt `.so` files in `jniLibs`, and generated
  build output. Closed-SDK stubs are regenerated only by their scripts
  (`scripts/make_discord_stub.py`, `scripts/generate_maesdk_stub.py`).
- Fork-specific behavior — no Play Store gate, MCPatch import, optional
  CurseForge, wallpaper accent, theme modes (schedule/sunrise/sunset/AMOLED)
  with per-mode accents, Shizuku/root updater, GitHub mod import, Xbox friends,
  Discord RPC via the Java gateway — is what makes this fork. Don't silently
  regress it to upstream behavior during merges.
- Licensing: Apache-2.0. Keep notices intact
  (`app/src/main/assets/licenses/`, `app/src/main/cpp/worldtools/NOTICE.txt`)
  when adding dependencies or vendored code.

## Release content & news

- `resources/launcher/changelog.json` + `news.json`: schema v1, newest-first,
  unique ids, UTC `...Z` timestamps; **English-only**. Validated by
  `scripts/validate_release_content.py`.
- A release = commit the changelog, tag `v*`, push the tag; the release
  workflow builds the APKs, converts the JSON into `RELEASE_NOTES.md`, and
  publishes the GitHub Release.
- In-app news: prepend one object to `news.json` (`id`, `title`, `summary`,
  `publishedAt`, `category`, optional `url` / `important` / `notify`), validate,
  then publish. Full steps: `.github/RELEASE_CONTENT.md`.

## Upstream sync

A scheduled workflow merges `upstream/main` into `dev` (PR `sync/upstream-main`;
conflicts open an issue "Upstream sync blocked"). When resolving conflicts:

- keep every fork feature listed above, even when upstream renamed things;
- port launcher changes under `app/src/main/java/org/levimc/launcher/**`; never
  overwrite the `minecraft/` JNI contract or `pojav_controls/` blindly;
- remember the comment guard applies only to lines you add yourself.

**Submodule forks are synced the same way.** `.gitmodules` points
`app/src/main/cpp/preloader` at the fork `sang765/preloader-android`; its
upstream is `LiteLDev/preloader-android`. The scheduled workflow only merges
the main repo, so whenever checking or merging `upstream/main` here, also
check every submodule whose `.gitmodules` URL is a `sang765/*` fork (map
`sang765/<repo>` -> `LiteLDev/<repo>`; preloader is the known case):

```bash
git -C app/src/main/cpp/preloader fetch https://github.com/LiteLDev/preloader-android HEAD
git -C app/src/main/cpp/preloader log --oneline HEAD..FETCH_HEAD        # upstream commits missing from the fork
git -C app/src/main/cpp/preloader rev-list --left-right --count HEAD...FETCH_HEAD
```

- Empty log (right count `0`): the fork already contains upstream — nothing
  to merge; just report that it was checked.
- New upstream commits: merge them into the fork branch inside the submodule
  exactly like the main repo — preserve fork-specific changes (e.g. the ARMv7
  hooks), resolve conflicts keeping fork features, push the branch to the
  fork remote, then pin the submodule in this repo to the merge commit as a
  separate `chore(submodule): ...` commit and open a PR (assignee + label,
  background CI watch, review handling after green). Never pin this repo to
  an upstream SHA the fork does not contain.
- Submodules that already point at their upstream (e.g. `libHttpClient` ->
  `microsoft/libHttpClient`) need no fork sync, only pin bumps.

## Quick recipes

- **Launcher feature**: branch `feat/<name>` -> Kotlin under
  `app/src/main/java/org/levimc/launcher/{core,ui}/` -> strings in
  `values/strings.xml` -> `./gradlew assembleDebug` (+ unit tests for core
  logic) -> PR using the template, with device-test notes -> watch CI in the
  background (no polling; code-affecting changes only).
- **Native / mod-loading bug**: look in the `preloader` submodule first; pin a
  submodule update as its own commit; keep `resources/preloader/` rules in sync.
- **Dependency update**: edit `gradle/libs.versions.toml`, build all variants
  (`assembleDebug assembleBeta assembleRelease`), and check R8 rules in
  `app/proguard-rules.pro` / `minecraft/consumer-rules.pro`.
- **New mod API behavior**: update the `examples/` projects so they stay a
  working reference.
