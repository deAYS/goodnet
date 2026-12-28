# Contributing to goodnet

Thank you for helping. goodnet is an early preview, so the code changes quickly.

## Before you start

- For a larger change, open an issue first so that we can agree on the approach.
- Keep each pull request to one topic.
- Contributions are licensed under the Mozilla Public License 2.0, the same as the project (see [LICENSE](LICENSE)).

## Build

The [README](README.md#build-from-source) lists what you need. From the repository root:

```
./build.ps1 -Release
```

## Test

Run the tests that touch your change. `-Only` takes files and folders, with commas between them:

```
pwsh -NoProfile -File build.ps1 -Test -Only tests/app/keys_test.iyi,tests/nav
```

Without `-Only` it runs all tests: more than 500 programs, some hours on a small PC. The tests make their windows off the screen and without sound. They start WebView2 processes and close them at the end.

GitHub runs the tests that need no window for every pull request. All tests are started by hand before a release.

## Rules for iyi code

- Calls into C or Win32 (FFI) are allowed only in modules marked `@[Unsafe("reason")]`. Keep those modules few and small.
- Write comments only where the code cannot explain itself.
- Use no filler words in code, interface text or documentation.

## Line endings

Use LF line endings. `.gitattributes` sets them for all text files.

## Commit messages

Use one line in the form `<type>: <subject>`, with the subject in lower case and no full stop:

```
fix: keep the address box true to the page
```

Common types are `feat`, `fix`, `docs`, `test`, `build`, `ci`, `refactor`, `perf` and `chore`. You can add a scope, as in `feat(kilim): ...` for changes to the vendored kilim.

Longer explanations go into the pull request description.

## Third-party code

[third_party/README.md](third_party/README.md) lists the changes to `third_party/kilim` and the iyi prelude patch. Update the list when you change either one.

## Pull requests

Fill in the pull request template. Before you open the pull request, check that:

- the tests that touch your change pass
- the commit subject has the form above
- no build output, personal data, real addresses or secrets are in the change

Git ignores the `build/` folder. Do not commit it.
