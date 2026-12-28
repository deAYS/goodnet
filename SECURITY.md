# Security policy

## Supported versions

Only the latest preview release is supported. Security fixes go to the main branch and into the next preview.

## Reporting a vulnerability

Please do not open a public issue for a security problem. Open the Security tab of this repository and choose "Report a vulnerability". This opens a private security advisory. Include:

- what you found, and what an attacker could do with it
- the steps to reproduce it, with a small example if you can
- the goodnet version (in Settings, About) and the Windows version

Do not send real personal data or passwords. Use test accounts and test pages.

We will confirm the report, work on a fix in the advisory, and tell you when it is released. If you want credit, we are glad to give it.

## Scope

In scope: goodnet itself, `native/wvshim`, the changes in `third_party/kilim`, the content pages, extension installation and verification, the import code, and agent access.

Out of scope: bugs in WebView2 or Chromium (report them to Microsoft), and bugs in extensions from the Chrome Web Store (report them to their authors).
