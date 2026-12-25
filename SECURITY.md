# Security policy

## Supported versions

Only the latest preview release is supported. Security fixes go to the main branch and into the next preview.

## Reporting a vulnerability

Please do not open a public issue for a security problem.

Report it privately with a GitHub security advisory: open the Security tab of this repository and choose "Report a vulnerability". Include:

- what you found and what an attacker could do with it
- the steps to reproduce it, with a minimal example where possible
- the goodnet version (in Settings, About) and the Windows version

Do not send real personal data, passwords or live account data in a report. Use test accounts and test pages.

We will confirm the report, work on a fix in the advisory, and tell you when a fix is released. We are glad to credit reporters who want credit.

## Scope

In scope: goodnet itself, `native/wvshim`, the changes in `third_party/kilim`, the content pages, extension installation and verification, the import code, and agent access.

Out of scope: bugs in WebView2 or Chromium (report them to Microsoft), and bugs in individual Chrome Web Store extensions (report them to the extension's author).
