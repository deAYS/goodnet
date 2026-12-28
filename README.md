# goodnet

A small web browser for Windows 10 and 11. Its tabs, toolbar and menus are a native program, not a web page. No account, no telemetry.

Written in **[iyi](https://github.com/iyilang/iyi)** and drawn with **[kilim](https://github.com/Tuntii/kilim)**.

![goodnet opens; a look at a link; two pages in one tab; the volume of a tab; names hidden from guests; Rewind](docs/media/goodnet.gif)

- Pull a line back through your day and bring back the tabs you had open.
- Put two pages side by side in one tab, or peek at a link without leaving the page.
- Make one tab louder or quieter than the others.
- Hide the names of your tabs with F9 while somebody looks at your screen.
- Fold the tabs away with Ctrl+S, and find tabs, bookmarks and commands with Ctrl+K.

Sites look and work as in Microsoft Edge, because the page engine is the same one, [WebView2](https://developer.microsoft.com/microsoft-edge/webview2/). Extensions come from the Chrome Web Store.

**[Download goodnet](https://github.com/deAYS/goodnet/releases/latest)** (6 MB, no administrator rights). Windows warns about programs it does not know, so read [how to install it](#install) first. This is an early preview: see [what it cannot do yet](#limits-in-this-preview).

## What makes it different

- The tabs, toolbar and menus are drawn with Direct2D and DirectWrite, without a second web engine.
- Animation is Full, Reduced or Off. At first it follows the "Animation effects" setting of Windows.
- Tabs come in four styles: Soft, Float, Pill and Quiet.
- Tabs can also stand in a sidebar that you can resize, with pinned tabs as icons on top.
- Ctrl+S folds the tabs to their icons in every layout, and opens them again.
- **Two pages in one tab:** drag a tab over the left or right side of a page, or choose "Open beside" for a link. "Unsplit into two tabs" ends it.
- **Peek at a link** with Shift and a click: its page opens on a card. Esc closes it, "Keep as tab" keeps it.
- Choose from six colour themes, each dark and light, any accent colour, and Mica or Acrylic on Windows 11.
- Tab corners, tab density, tab width and the toolbar's buttons are yours to choose too.
- A new tab has a search box, up to eight shortcuts and a turning globe. A wallpaper or your own picture can take the globe's place.
- **Ctrl+K** finds tabs, bookmarks, history, settings and commands. It also answers sums, such as `18% of 240`.
- Ctrl+Shift+F looks for a word in all open tabs and shows the line around it. Enter goes to the place.
- Each tab has its own volume. Turn the wheel over its speaker to make it quieter, or up to three times as loud. A right click on the speaker can keep the volume for the site.
- **Hide this part**, in the right-click menu, takes a box off a site for good. The address box can bring it back.
- **Tell me what is new here**, in the same menu, marks a page. When you come back, green lines show what is new or changed.
- Ctrl+Shift+C copies the page's address without its trackers. "Copy clean link" does the same for a link.
- "Show QR code" shows the page's address as a code for your phone's camera. The code is made on your PC.
- **Rewind** shows the tabs you had open at any time, up to six days back, and opens them again. It is in goodnet's menu.
- **Guests are watching** (F9) hides the names of your other tabs and your suggestions while somebody looks at your screen. Other tabs are silent, except for a call.
- Windows and tabs come back after a crash, an update or a restart.
- goodnet checks each extension from the Chrome Web Store, and shows its permissions before it is added.
- Import bookmarks and history from Chrome, Edge, Dia and Firefox. Passwords, cookies, payment cards and addresses are never read.
- WebView2 can save your passwords and fill in forms. You can turn both off in Settings > Privacy.
- goodnet can remember the user name or mail address you sign in with, never the password. It fills one in only when you choose it.
- A site that wants your camera, microphone or location asks on a card, and goodnet remembers your answer.
- AI agents can use goodnet over the Model Context Protocol (MCP), but only if you turn it on. Each connection asks first, and an agent sees only the tabs it opened or you shared with it.

## Made with iyi and kilim

goodnet is written in [iyi](https://github.com/iyilang/iyi), a friendly, fast programming language. Its tabs, menus, cards and animations are drawn with [kilim](https://github.com/Tuntii/kilim), the interface toolkit for iyi. A layer of C++ connects both to WebView2.

Both are open source, and goodnet would not be here without them. If you like what you see, give them a star, and try them for a program of your own.

## Privacy

goodnet has no account and sends no telemetry. Its data stays on your PC, in `%LOCALAPPDATA%\goodnet`.

History and bookmarks are not encrypted: anyone who can use your Windows account can read them.

goodnet notes problems in `logs\goodnet.log`, and writes `crash.log` when it stops on an error. Crash reports of the page engine stay in the same folder. None of this is sent anywhere.

### Passwords and forms

- The page engine keeps the passwords you let it save, and what you type into forms, in the same folder.
- It encrypts passwords for your Windows account. A program that runs as you can still open them, as with other browsers.
- Private windows and the tabs of AI agents save none and are offered none.
- "Save passwords" and "Fill in forms" in Settings > Privacy are on at first.
- "Clear browsing data" deletes them only when you tick "Passwords" and "What you typed in forms".

### Names you sign in with

- goodnet itself remembers user names and mail addresses, on your PC only. They are in `%LOCALAPPDATA%\goodnet\data\names.json`, and this file is not encrypted.
- It keeps at most 5 names for a site, and 500 sites. A name you have not used for a year is deleted.
- A name is kept only when a sign-in went through, and only from the field for it.
- What you type into a password field is never kept. What looks like a password, a code or a card number is not kept as a name either.
- A site cannot tell that goodnet knows a name before you choose it. But a page that watches the mouse sees it leave for the list, as for any window over the page.
- Private windows, the tabs of AI agents and a tab you share with one keep no names and show none.
- "Remember names and mail addresses" in Settings > Privacy turns it off. "What you typed in forms" in "Clear browsing data" deletes the names.

### Passwords in addresses

- Some sites put a password, a code or a token into the address of a page. goodnet takes out those it knows by their names.
- They are not in history, restored tabs, closed tabs, Rewind or suggestions, nor in the title of a page that has none of its own.
- A page brought back opens without them.
- Bookmarks stay as you made them, and the page engine and the site have their own records.

### Rewind

- Rewind keeps which tabs were open when: address, title, window, and whether a tab was pinned.
- Its file is `%LOCALAPPDATA%\goodnet\data\rewind.log`, for today and the six days before, 4 MB at most. Only your Windows account can open it. It is not encrypted.
- Private windows, the tabs of AI agents, and passwords and sign-in codes in addresses are never in it.
- What you clear or remove in your history goes from Rewind too. With history off, Rewind keeps nothing.
- A button in Settings > Privacy clears Rewind alone.

### Peeks, volumes and hidden parts

- A page you only peeked at is in your history if you looked at it for more than five seconds, or kept it.
- It is in the restored tabs, in Rewind and in the list of closed tabs only if you kept it.
- A volume you keep for a site is on your PC, for at most 300 sites and until a year without a visit. Private windows neither keep nor use one.
- A part you hide is kept on your PC with its site and what it is known by: names in the page, its title, and the first words of an entry you hide from a list.
- Hidden parts are kept for at most 300 sites. One that is not found for 90 days is deleted.
- A private window forgets its hidden parts when it closes. It does not use the others, as a site could know you by what is missing.
- A site can see that a box is not displayed, as with any page that is styled, but not who did it.
- "Clear browsing data" deletes volumes and hidden parts with the history.

### Pages you marked

- For a page with "Tell me what is new here", goodnet keeps its address, the days you were there, and hashes of its texts. It keeps no text and no title.
- It keeps at most 200 pages. One you did not open for a year is deleted.
- "Clear browsing data" deletes them with the history. A page you take out of the history loses its mark.
- Private windows and the tabs of AI agents have none of this.
- A site cannot see that its page is marked, and nothing is sent.

### What goodnet sends by itself

- When you install an extension, goodnet contacts the Chrome Web Store. Once a day it asks there for updates, with the ID and version of each extension you have and the version of the page engine.
- Once a day, and when you press "Check now" in Settings, goodnet asks GitHub for a newer goodnet, and downloads it if there is one.
- An update is installed when you restart or close goodnet, and only if its signature is right.
- goodnet may load the icon of the site you open at a larger size, from the address the site gives and without cookies. A private window does not.

None of these carries an account or an ID of you.

### What the page engine sends

The page engine is Microsoft Edge WebView2.

- Microsoft Defender SmartScreen is part of it and is on. It checks the addresses you open and the files you download with Microsoft, in private windows too.
- SmartScreen sends what the [Microsoft Privacy Statement](https://aka.ms/privacy) describes. "SmartScreen for Microsoft Edge" in Windows Security turns it off.
- The engine keeps itself up to date. Its other diagnostics follow your Windows privacy settings.
- goodnet has turned off the sending of the engine's crash reports.

### Searches and AI agents

- What you type in the address box goes to a search engine only when you search.
- If you turn on agent access, what an agent reads goes to the service behind that agent.
- Your passwords do not. goodnet does not tell an agent what a password field holds or what the engine filled in.
- This holds also when the page shows a password in plain text or puts it in its address.
- A page can still give a password away on purpose. A password that is a plain word stays in the page's own text, as the gap would tell it.
- goodnet asks you before an agent sends a payment form, or a form with a password that you typed or the engine filled in. "Allow once" is for this one time.
- That check is a best guess. It sees the page's own forms, and what a page's script sends in the seconds after the agent did something.
- It does not see a password that the page has encrypted itself first.

## Install

1. Download `goodnet-setup-0.1.3.exe` from the [latest release](https://github.com/deAYS/goodnet/releases/latest). If your browser says that the file is not often downloaded, choose to keep it.
2. If you like, check the file: run `Get-FileHash goodnet-setup-0.1.3.exe` in PowerShell, in the folder of the download. The long number must be the one on the release page. Capital letters do not matter.
3. Run it. Windows shows a blue box, "Windows protected your PC", because the installer has no paid certificate yet. Click "More info", then "Run anyway". Or [build goodnet yourself](#build-from-source).
4. Open goodnet from the Start menu. On its first page you can choose a theme and a layout, import bookmarks and history, and make goodnet the default browser.

goodnet installs for your account only, into `%LOCALAPPDATA%\Programs\goodnet`, and needs no administrator rights. Nearly every Windows 10 and 11 has the WebView2 Runtime already. If it is missing, setup downloads it from Microsoft, and Windows may ask for permission.

With Smart App Control on (Windows 11), Windows blocks programs without a certificate. goodnet cannot be installed there yet.

To remove goodnet, use Settings > Apps in Windows. It asks whether your goodnet data should go too, and keeps it unless you say yes.

## Build from source

You need:

- Windows 10 or 11, x64
- PowerShell 7: `winget install --id Microsoft.PowerShell -e`
- [iyi 0.22.0](https://github.com/iyilang/iyi/releases/tag/v0.22.0), exactly this version: `Expand-Archive iyi-0.22.0-windows-x86_64.zip "$env:LOCALAPPDATA\Programs\iyi"`. If you put it somewhere else, add its `bin` folder to the PATH
- Visual Studio Build Tools with "Desktop development with C++": `winget install --id Microsoft.VisualStudio.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"`
- CMake 4.0 or newer: `winget install --id Kitware.CMake -e`. The one inside Visual Studio 2022 is older
- Inno Setup 6, only for `-Package`: `winget install --id JRSoftware.InnoSetup -e --scope user`

The first build downloads the WebView2 SDK from nuget.org and checks its hash. Run these from the repository root in PowerShell 7:

```
./build.ps1 -Release                 # build\goodnet.exe and build\wvshim.dll
./build.ps1 -Test -Only tests/nav    # build and run the tests of a folder or a file
./build.ps1 -Test -NoWindow          # only the tests that need no window
./build.ps1 -Test                    # all tests: more than 500 programs, some hours on a small PC
./build.ps1 -Package                 # release build, then build\goodnet-setup-<version>.exe and its .sha256 file
```

goodnet runs only once for each user. If an installed goodnet is open, `build\goodnet.exe` hands its address to that one. Both use the same data in `%LOCALAPPDATA%\goodnet`.

The installer version comes from the `VERSION` file, and `src\app\version.iyi` must match it.

## Project layout

```
src/            iyi source: app, frame, tabs, content, store, import, permissions, web, agent and more
native/wvshim/  wvshim.dll, a C++ layer over WebView2 (CMake)
third_party/    vendored kilim and the iyi prelude patch, with notes
pages/          bundled content pages: HTML, CSS and JavaScript
assets/         application icon and resource script
installer/      Inno Setup script and installer image
tests/          iyi tests
tools/          icon generator, release script and signing tool, and a manual check for agent access
docs/           architecture overview
```

## Limits in this preview

- goodnet runs on Windows 10 and 11, x64 only. There is no sync, and the interface is in English only.
- Two pages in one tab need 320 pixels each, at 100 % scaling. A narrower window shows only the one in use.
- If the page you are not in asks for the camera or your location, the question waits until you go to that page.
- "Guests are watching" hides names, not pages. A page you go to is seen, and so is a tab's name when the mouse rests on it for a second.
- It does not cover other programs, a file window of Windows, or a name the page engine has filled in already.
- WebView2 saves your passwords, but there is no list of them yet, no import and no export. You can delete them only all together.
- With "Save passwords" off, passwords saved before are still filled in until you delete them.
- WebView2 does not ask to save a password in a sign-in popup, though a saved password is filled in there.
- The list of names does not come in a sign-in popup, nor in a frame inside a frame. In a frame it comes with a press of the mouse, not with the Down key.
- Where WebView2 has saved a password for the site, its own list comes in place of the list of names.
- Web push notifications are not available in WebView2.
- Protected videos and some videos from other sites cannot be louder than 100 %. The volume card says so.
- A game that is already playing may need a reload before you can change its volume. The volume card has the button.
- "Hide this part" does not work on goodnet's own pages, the Chrome Web Store, PDFs or files of your PC.
- It hides a frame only as a whole, and the sound of a frame from another site goes on.
- When in doubt it hides nothing, so a part can come back when a site has changed a lot. A site that shows a part again and again wins.
- "Tell me what is new here" looks at a page only when you open it, and not into frames.
- It can miss a small change, above all on your first visit after marking. Now and then it marks something you would not call new.
- Native messaging is blocked, so extensions that need a program on your PC will not work.
- Support for screen readers is new. Please [report](https://github.com/deAYS/goodnet/issues) what is missing or named badly.
- The installer and the program have no code signing certificate, so Windows warns before the first start (see [Install](#install)).

## Documentation

- [Architecture](docs/architecture.md)
- [Contributing](CONTRIBUTING.md)
- [Security policy](SECURITY.md)
- [Code of conduct](CODE_OF_CONDUCT.md)
- [Changelog](CHANGELOG.md)
- [Trademarks](TRADEMARKS.md)

## License

goodnet is licensed under the [Mozilla Public License 2.0](LICENSE). The code and the font of others in it keep their own licenses, which are in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt). [third_party/README.md](third_party/README.md) lists what was changed in that code.

The name "goodnet" and the logo are covered by [TRADEMARKS.md](TRADEMARKS.md).
