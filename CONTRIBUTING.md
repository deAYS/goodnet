# Contributing to goodnet

goodnet is an early preview, so the code changes quickly. Thank you for helping.

## Before you start

- For a larger change, open an issue first so the approach can be agreed.
- Keep each pull request to one topic.
- Contributions are licensed under the Mozilla Public License 2.0, the same as the project (see [LICENSE](LICENSE)).

## Build

The requirements are listed in the [README](README.md#build-from-source). From the repository root:

```
./build.ps1 -Release
```

## Test

```
pwsh -NoProfile -File build.ps1 -Test
```

That is more than 500 test programs, each compiled by itself: some hours on a small PC. To run one test file or folder, pass its path with `-Only`, several with commas between them: `-Only tests/app/keys_test.iyi,tests/nav`. The tests make their windows off the screen and without sound. They start WebView2 processes and close them at the end of a run.

GitHub runs the tests that need no window for every pull request. All of them are started by hand before a release.

## Rules for iyi code

- The iyi rules apply without exceptions.
- Calls into C or Win32 (FFI) are allowed only in modules marked `@[Unsafe("reason")]`. Keep those modules few and small.
- Write comments only where the code cannot explain itself.
- No filler wording in code, interface text or documentation.

## Line endings

Use LF line endings. `.gitattributes` sets LF for `.iyi` files; keep other text files LF too.

## Commit messages

Use one line in the form `<type>: <subject>`, with the subject in lower case and no full stop, for example:

```
fix: keep the address box true to the page
```

Common types are `feat`, `fix`, `docs`, `test`, `build`, `ci`, `refactor`, `perf` and `chore`. A scope in parentheses is allowed, for example `feat(kilim): ...` for changes to the vendored kilim.

Put longer explanations in the pull request description.

## Third-party code

Changes to `third_party/kilim` and the iyi prelude patch are listed in [third_party/README.md](third_party/README.md). Keep that list up to date when you change either one.

## Pull requests

Fill in the pull request template. Before you open the pull request, make sure:

- the tests that touch your change pass
- the commit subject follows the format above
- no build output, personal data, real addresses or secrets are in the change

The `build/` folder is ignored by git. Do not commit it.
