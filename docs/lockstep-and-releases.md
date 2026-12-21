# The lockstep and releases

The devkit pins GUI.Forms by a major with a floor, not by an exact commit,
and its CI proves, for every GUI.Forms advance, that the devkit builds,
runs and hits its caches against that build before publishing for it. This
page gives the resolution rules, the workflows that do the proving and
publishing, and what they mean for an app.

GUI.Forms does its best not to make breaking changes, it is moving toward a
stable ABI, and there have been few changes since 1.0. A pin by major takes
each green build in range; an app that ships builds its release at an exact
revision (`--revision <sha>`) and moves it by choice.

## The pin

`devkit.toml`:

```toml
[gui_forms]
repository = "malkuth-software/gui_forms"
major = 1
minimum = "1.0.6"
minimum_revision = "<a full GUI.Forms commit>"
channel = "main"
platforms = ["linux-x64", "linux-arm64", "macos-arm64", "windows-x64"]
```

`harness/harness/resolve_gui_forms.py resolve` lists GUI.Forms' releases and
takes the first candidate that:

- on the `main` channel is a `build-<sha>` pre-release (newest first), on
  the `stable` channel a `v<major>.*` release (highest first);
- carries the SDK and the compiler cache for every platform in `platforms`
  (a platform publishes only when its build passed, so all present means
  green) and the SDK manifest;
- has the pinned major and a version of at least `minimum`;
- when `minimum_revision` is set, is that commit or descends from it;
- was built with the LLVM release the harness pins (23.1.7).

**Raise `minimum`** in the commit that first uses API from a newer GUI.Forms
version. GUI.Forms also gains API without a version bump: then **set
`minimum_revision`** to the first GUI.Forms commit carrying it, in the commit
that first uses it. An app's `devkit.toml` has the same `[gui_forms]` table
(without `minimum_revision`) and a `[checks]` profile.

The result goes to `.ci/gui_forms-resolved.json`: the tag, commit, version,
SDK manifest and each platform's asset names and SHA-256. Every devkit
package copies it into its own manifest, so a devkit build always says which
GUI.Forms it was built on. `fetch` unpacks the SDK at the fixed path
`.sdk/gui-forms-sdk` whatever the revision, so compiler cache entries keep
hitting across GUI.Forms advances.

## The lockstep run

When GUI.Forms' main advances and every platform has published, GUI.Forms
sends the devkit a `repository_dispatch` event, `gui-forms-advanced`, with
the commit. `.github/workflows/lockstep.yml` then:

1. **pin**: resolves exactly that GUI.Forms build (`resolve --revision`);
2. **harness**: runs the harness, packaging and Pocket Reference tool tests
   and the strict checks over `views` and `programs`;
3. **build**: `build.yml` on all four platforms against that build, with the
   devkit's compiler cache and the build guard: the views, programs, Pocket
   Reference and their tests, then packages and smoke-launches them;
4. **cache-proof**: `cache-proof.yml` (below);
5. **publish**: on success, publishes each platform's devkit compiler cache
   and packages into the pre-release `gf-<GUI.Forms sha>`, made on the
   devkit commit (`publish_cache.py --tag gf-<sha> --asset ...`),
   through `publish-devkit-cache.yml`. The tag must name the GUI.Forms
   commit the build recorded (`ci.release_tag_prefix` and
   `ci.release_tag_record` in `harness/projects/gui_forms_devkit.toml`) and
   point at the tested devkit commit. A `gf-` release of the same GUI.Forms
   commit made on an older devkit commit, or a checkpoint's, is replaced;
6. **prune**: keeps the five newest `gf-` pre-releases and any pinned
   (`prune_cache_releases.py --tag-prefix gf- --apply`), in the same
   workflow;
7. **report**: on failure, nothing is published and one open issue,
   "Lockstep red at GUI.Forms <sha>", names the GUI.Forms commit (a second
   failure at the same commit finds the open issue instead of opening
   another).

Runs never overlap (`concurrency: devkit-lockstep`). To run it by hand, use
**Run workflow** with a GUI.Forms commit, or leave it empty for the newest
green build in the major.

### Caches for GUI.Forms checkpoints

A consumer building against a GUI.Forms checkpoint (a `checkpoint/*`
branch) needs the cache of that revision, not of the newest main advance.
`.github/workflows/gui-forms-head.yml` builds the devkit against any
GUI.Forms ref; for a `checkpoint/*` branch it then runs the same publish
and prune jobs (`publish-devkit-cache.yml`), so the cache and packages land
in `gf-<GUI.Forms sha>` under the same name, which
`devkit_cache.py restore --revision <sha>` prefers. Start it with **Run
workflow** and the branch name, or from GUI.Forms with `repository_dispatch`
type `gui-forms-checkpoint` and `{"ref": "checkpoint/<name>"}`.

A checkpoint's release is titled "Checkpoint cache". It never replaces an
existing `gf-` release; the lockstep replaces it when that same commit
advances main. Checkpoint releases count toward the five the prune keeps.

## The cache proof

Because the pin moves, `.github/workflows/cache-proof.yml` proves that the
caches keep loading as GUI.Forms advances. It runs with every lockstep run,
nightly and by hand. For each platform:

| Row | GUI.Forms SDK | Passes when |
|---|---|---|
| current | the lockstep revision R | hits are at least 99% of the expected |
| previous | R-1, the previous green build at or above both floors | hits are at least 99% of the expected |
| stable | the newest `v1.*` release | recorded; warns below 50% |
| floor | `devkit.toml`'s minimum (weekly and by hand) | recorded; warns below 50% |

Expected hits are computed, not guessed: an object whose recorded inputs are
byte identical here must hit (`devkit_cache.py expect`). When no green build
before R is at or above the floors, the previous row is skipped with a
notice. The proof also builds GUI.Forms itself at R from GUI.Forms' own
published cache, which must give at least 98%.

## Pull requests and pushes

`.github/workflows/pull-request.yml` runs on every pull request and push to
main:

- the harness, packaging and Pocket Reference tool tests, the strict checks
  over `views` and `programs`, and a warning when `HOUSE_STYLE.md` has
  drifted from the canonical copy;
- **newest**: a build against the newest green GUI.Forms build that the
  lockstep has published a devkit cache for (`resolve --cached`). A pull
  request is not a GUI.Forms advance, so it builds against the GUI.Forms its
  restored cache was filled on; testing a newer GUI.Forms is the lockstep's
  job;
- **floor** (pull requests only): a build against the newest build of
  `devkit.toml`'s `minimum`, so a change cannot quietly raise the floor.

## The devkit's releases

A tag `v<x.y.z>` on main runs `.github/workflows/release.yml`: it builds every
platform against the newest GUI.Forms build with a devkit cache (as a pull
request does), packages and smoke-launches the programs and Pocket
Reference, and publishes the release `v<x.y.z>` with `SHA256SUMS.txt` and
`gui_forms-resolved.json`. Every platform must have resolved the same
GUI.Forms build, or the release stops. **Run workflow** with a version makes
a draft release instead. Releases carry no harness, toolchain or cache.

## What this means for your app

- An app's first build takes the newest green GUI.Forms build in its
  pin's range. It stays on that build; `python3 build.py --resolve`
  moves it.
- The GUI.Forms builds the devkit was proven against are the ones with a
  `gf-<sha>` pre-release in the devkit's releases.
- The devkit commit your app uses is the one in `harness.lock`; moving it is
  your choice (`lock.py bump`, see
  [Using it with a product](using-with-a-product.md#keep-it-current)).
