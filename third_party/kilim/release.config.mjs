// semantic-release: run by the release job in .github/workflows/ci.yml after every
// push to master whose CI passed. Commits follow Conventional Commits: feat and
// breaking changes make a minor release (pre-1.0), fix and perf a patch; other types
// make none. A release writes CHANGELOG.md and the version the quick start pins, and
// commits both to master with [skip ci].

// `#` starts an issue reference only before a digit, so iyi method names in commit
// bodies (`Widget#layout`) are not read as issues. A RegExp, because the parser
// escapes string prefixes.
const parserOpts = { issuePrefixes: [/#(?=\d)/] };

export default {
  branches: ["master"],
  tagFormat: "v${version}",
  plugins: [
    [
      "@semantic-release/commit-analyzer",
      {
        preset: "conventionalcommits",
        parserOpts,
        // Matching rules win over the preset's defaults (feat: minor); breaking is held to minor before 1.0.
        releaseRules: [
          { breaking: true, release: "minor" },
        ],
      },
    ],
    [
      "@semantic-release/release-notes-generator",
      {
        preset: "conventionalcommits",
        parserOpts,
        presetConfig: {
          types: [
            { type: "feat", section: "Features" },
            { type: "fix", section: "Bug Fixes" },
            { type: "perf", section: "Performance" },
            { type: "docs", hidden: true },
            { type: "bench", hidden: true },
            { type: "ci", hidden: true },
            { type: "chore", hidden: true },
            { type: "refactor", hidden: true },
            { type: "test", hidden: true },
          ],
        },
      },
    ],
    ["@semantic-release/changelog", { changelogFile: "CHANGELOG.md", changelogTitle: "# Changelog" }],
    [
      "@semantic-release/exec",
      {
        prepareCmd:
          "sed -i -E 's#(github.com/tuntii/kilim[ @])v[0-9]+[.][0-9]+[.][0-9]+#\\1v${nextRelease.version}#g' docs/quick-start.md && " +
          "sed -i -E 's#^pub VERSION = \"[^\"]*\"#pub VERSION = \"${nextRelease.version}\"#' kilim/version.iyi",
      },
    ],
    [
      "@semantic-release/git",
      {
        assets: ["CHANGELOG.md", "docs/quick-start.md", "kilim/version.iyi"],
        message: "chore(release): ${nextRelease.version} [skip ci]\n\n${nextRelease.notes}",
      },
    ],
    ["@semantic-release/github", { successComment: false, failTitle: false }],
  ],
};
