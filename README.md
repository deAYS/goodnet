# goodnet

A small web browser for Windows 10 and 11. Its tabs, toolbar and menus are a native program, not a web page. No account, no telemetry.

Written in **[iyi](https://github.com/iyilang/iyi)** and drawn with **[kilim](https://github.com/Tuntii/kilim)**.

![goodnet opens; a look at a link; two pages in one tab; the volume of a tab; names hidden from guests; Rewind](docs/media/goodnet.gif)

- Pull a line back through your day and bring back the tabs you had open.
- Put two pages side by side in one tab, or peek at a link without leaving the page.
- Make one tab louder or quieter than the others.
- Hide the names of your tabs with F9 while somebody looks at your screen.
- Fold the tabs away with Ctrl+S, and reach anything with Ctrl+K.

Sites look and work as in Microsoft Edge, because the page engine is the same one, [WebView2](https://developer.microsoft.com/microsoft-edge/webview2/), and extensions come from the Chrome Web Store.

**[Download goodnet](https://github.com/deAYS/goodnet/releases/latest)** (6 MB, no administrator rights) and read [how to install it](#install), as Windows warns about programs it does not know. This is an early preview: see [what it cannot do yet](#limits-in-this-preview).

## What makes it different

- **Native frame.** The interface is not a web page. It is drawn with Direct2D and DirectWrite, so the browser frame does not run a second web engine.
- **Smooth motion, with a choice.** Motion has three levels: Full, Reduced and Off. By default it follows Windows' "Animation effects" setting.
- **Soft tabs.** The active tab joins the toolbar as one shape. Float, Pill and Quiet styles are also available.
- **Vertical tabs.** Tabs can sit in a sidebar, with pinned tabs as an icon grid on top. It resizes.
- **Fold the tabs.** Ctrl+S folds the tabs to their icons in every layout, and opens them again. With the tabs on top, the page gets the height of a row, or the address box the width. The page moves to its new place and is laid out once.
- **Two pages in one tab.** Two pages stand side by side as one entry of the tabs, with a divider you can drag. Pull a tab over the left or right side of a page, choose "Show beside this page" in a tab's menu or "Open beside" for a link, or "Show two pages" in Ctrl+K. The page you go to has a green edge for a moment; a click, Ctrl+Alt+Left and Right, or F6 go to the other one. The two are restored, closed and brought back together, and "Unsplit into two tabs" ends it. The one speaker of the two is for the page that is heard, and the card of its volume says which one that is.
- **Peek at a link.** Shift and a click on a link shows its page on a card over the one you read, which waits where it is, dimmed. It is a real page: signed in, with its keys and Ctrl+F, and a link in it goes on inside the card. Esc, the x or a click beside the card closes it, with no tab left behind; "Keep as tab" makes a tab of it without loading it again. "Peek" is in a link's menu too, and in Ctrl+K for the link in use. Settings gives Shift and a click back to a new window. One peek at a time, and none by an AI agent.
- **Make it yours.** Six colour themes, each dark and light, any accent colour, tab corners, density and width, the toolbar's buttons, the new tab background, and Mica or Acrylic on Windows 11.
- **Pinned tabs.** Pinned tabs sit together at the start of the strip and keep their icons.
- **A new tab drawn by the frame.** It has a search box, up to eight shortcuts that can be dragged and put into folders, and a turning 3D wireframe globe that leans toward the pointer. Six wallpapers painted by goodnet itself, or up to twelve pictures of your own, can take the globe's place, dimmed and blurred as you like. No page loads until you go somewhere.
- **Ctrl+K command bar.** Jump to tabs, bookmarks, history, settings and browser commands. It also answers sums and changes of unit, such as `18% of 240` or `5 ft in cm`, on your PC.
- **Find in all tabs.** Ctrl+Shift+F looks for a word in the pages of all open tabs and shows the line around it; Enter goes to the place. The pages do not notice, and unloaded tabs stay unloaded.
- **A volume for each tab.** Turn the wheel over a tab's speaker: a quiet video goes up to three times as loud, a loud one goes down, and the other tabs stay as they are. A right click on the speaker shows the slider and keeps the volume for the site.
- **Hide this part.** Right click a box you never want to see again, a sign-up box or a row of shorts, and it is gone on that site, before the page is drawn, also after the site was rebuilt. The address box says how many parts are hidden, shows each where it is, and brings them back.
- **What is new here?** Mark a page, a thread, patch notes, a price list. When you come back, a green line stands beside each part that is new or changed, and a small card says "2 new parts since Monday" and takes you from one to the next. Times, counters, ads and what is another on every visit are left out.
- **Clean links.** Ctrl+Shift+C copies the page's address without the parts that only follow people from site to site, and "Copy clean link" in the page menu does it for a link.
- **To your phone, without an account.** "Show QR code" in Ctrl+K or the page menu shows the page's address as a code for a phone's camera. It is made on your PC; nothing is sent.
- **Rewind.** Pull a line back through your day and see which tabs were open at any time, up to six days back. Bring back one of them or all that are gone; they come back where they were and load when you look at them, and Undo takes them away again. It is in goodnet's menu and in Ctrl+K.
- **Guests are watching.** Press F9 before you share your screen or someone looks over your shoulder: names and icons of all tabs but the page you show turn into plain bars, the address box, Ctrl+K and the menus offer nothing of yours, and the other tabs are silent, except for a call. F9 again, or "Done" at the top, brings everything back as it was. When a page begins to share your screen, goodnet offers it.
- **Session restore.** Windows and tabs come back after a crash, an update or a restart. Restored tabs wait until you show them.
- **Extensions from the Chrome Web Store.** Install from a store item page. Each package is verified before it is unpacked, and its permissions are shown before it is added.
- **Import from Chrome, Edge, Dia and Firefox.** Bookmarks and history, and the site icons of Chromium browsers. Passwords, cookies, payment cards and addresses are never read.
- **Saved passwords and forms.** The page engine, WebView2, asks to save the password as you sign in and fills it in the next time, and offers the names and addresses you typed before. Two switches in Settings > Privacy turn it off, "Clear browsing data" deletes it, and private windows have none of it.
- **Remembers who you are, never the password.** For those who don't let a browser keep their passwords: goodnet remembers which user name or mail address you signed in to a site with. The next time, a press into the field shows it, and a press on it or Enter fills it in. Nothing is filled in by itself, so a site is not told who you are before you say so. The x in a row forgets a name.
- **Permission cards.** Camera, microphone, location and other requests appear as cards under the address box, and the answer is remembered per site.
- **Optional agent access over MCP.** An AI agent that speaks the Model Context Protocol can use goodnet, but only after you turn it on. Each connection asks first, and an agent sees only the tabs it opened or you shared with it. It is off by default.

## Made with iyi and kilim

goodnet is written in [iyi](https://github.com/iyilang/iyi), a friendly, fast programming language. Its tabs, menus, cards and animations are drawn with [kilim](https://github.com/Tuntii/kilim), the interface toolkit for iyi. A layer of C++ connects both to WebView2.

Both are open source, and goodnet would not be here without them. If you like what you see, give them a star, and try them for a program of your own.

## Privacy

goodnet has no account and sends no telemetry. Its data stays on your PC, in `%LOCALAPPDATA%\goodnet`. When goodnet itself stops on an error it writes `crash.log` there and sends it nowhere. Crash reports of the page engine stay in the same folder and are not sent either.

Passwords you let it save, and what you type into forms, are kept by the page engine in the same folder. It keeps passwords encrypted for your Windows account; a program that runs as you can still open them, as with other browsers. Private windows and the tabs of AI agents save none and are offered none. "Save passwords" and "Fill in forms" in Settings > Privacy are on at first; "Passwords" and "What you typed in forms" in "Clear browsing data" are deleted only when you tick them.

The user names and mail addresses goodnet itself remembers are in `%LOCALAPPDATA%\goodnet\data\names.json`, on your PC only, at most 5 for a site and 500 sites, and a name you have not used for a year goes. The file is not encrypted. A name is kept when a sign-in went through, and only from the field for it; what was typed into a password field is never kept, and what looks like a password, a code or a card number is not kept as a name either. A site cannot tell that goodnet knows a name before you choose it, except that a page which watches the mouse sees it leave for the list, as for any window over the page. Private windows, the tabs of AI agents and a tab you share with one keep no names and show none. "Remember names and mail addresses" in Settings > Privacy turns it off, and "What you typed in forms" in "Clear browsing data" deletes the names.

Some sites put a password, a code or a token into the address of a page. goodnet takes such values, known by their names, out of what it keeps of an address: history, the tabs it brings back, closed tabs, Rewind and the suggestions, and out of the title of a page that has none of its own. A page brought back opens without them. Bookmarks stay as you made them, and the page engine and the site have their own records.

A volume you keep for a site is on your PC too, for at most 300 sites and until a year without a visit. "Clear browsing data" takes it with the history, and private windows neither keep nor use one.

A part of a page you hide is kept on your PC with its site and with what it is known by: names in the page, its title, and the first words of an entry you hide from a list. At most 300 sites; one that is not found for 90 days goes. "Clear browsing data" takes them with the history. A private window forgets its own when it closes and does not use the others, as a site could know you by what is missing. A site can see that a box is not displayed, as with any page that is styled, but not who did it.

For a page you marked with "Tell me what is new here" goodnet keeps its address, the days you were there, and hashes of its texts: no text, no title. At most 200 pages; one you did not open for a year goes. "Clear browsing data" takes them with the history, and a page you take out of the history loses its mark. Private windows and the tabs of AI agents have none of it. A site cannot see that its page is marked, and nothing is sent.

A page you only peeked at is in your history once you looked at it for more than five seconds, or kept it. It is not in the tabs that are restored, in Rewind or in the list of closed tabs unless you kept it.

For Rewind goodnet keeps which tabs were open when: address, title, window, and whether a tab was pinned. It is one file, `%LOCALAPPDATA%\goodnet\data\rewind.log`, for today and the six days before, 4 MB at most, that only your Windows account can open; it is not encrypted. Private windows, an AI agent's tabs and passwords and sign-in codes in addresses are never in it. What you clear or remove in your history goes from it too, with history off nothing is kept, and Settings, Privacy has a button that clears it alone.

What goodnet sends by itself:

- **Chrome Web Store.** Installing an extension contacts it, and once a day goodnet asks it for updates to the extensions you have, with the ID and version of each and the version of the page engine.
- **GitHub.** Once a day, and when you press "Check now" in Settings, goodnet asks whether a newer goodnet is out, and downloads it if so. It is installed when you restart or close goodnet, and only if its signature is right.
- **The site you open.** goodnet may load the site's icon at a larger size, from the address the site gives and without cookies. A private window does not.

None of these carries an account or an ID of you.

What the page engine, Microsoft Edge WebView2, sends:

- **Microsoft Defender SmartScreen** is part of it and is on. It checks the addresses you open and the files you download with Microsoft, in private windows too, and sends what the [Microsoft Privacy Statement](https://aka.ms/privacy) describes. "SmartScreen for Microsoft Edge" in Windows Security turns it off.
- It keeps itself up to date, and its other diagnostics follow your Windows privacy settings. goodnet has switched the sending of its crash reports off.

What you type in the address box goes to a search engine only when you search. If you turn on agent access, what an agent reads goes to the service behind that agent. Your passwords do not: goodnet leaves what a password field holds, or the engine filled in, out of what an agent is told, also when the page shows it in plain text or puts it in its address. A page can still give it away on purpose, and a password that is a plain word is not taken out of the page's own text, as the gap would tell it. Before an agent sends a form with a password in it, one you typed or one the engine filled in, goodnet asks you, as it does for a payment form: "Allow once" is for this one time. The check is a best guess. It sees the page's own forms and what a page's script sends in the seconds after the agent did something, but not a password the page has encrypted itself first.

## Install

1. Download `goodnet-setup-0.1.1.exe` from the [latest release](https://github.com/deAYS/goodnet/releases/latest). Your browser may say that the file is not often downloaded; choose to keep it.
2. If you like, check that it arrived whole. In PowerShell, in the folder of the download: `Get-FileHash goodnet-setup-0.1.1.exe`. The long number must be the one on the release page, in capital letters or not.
3. Run it. Windows shows a blue box, "Windows protected your PC", because the installer has no paid certificate yet. Click "More info", then "Run anyway". If you would rather not, [build goodnet yourself](#build-from-source).
4. goodnet is in the Start menu. Its first page lets you choose a theme and a layout, bring your bookmarks and history along, and make goodnet the default browser.

It installs for your account only, into `%LOCALAPPDATA%\Programs\goodnet`, and needs no administrator rights. Nearly every Windows 10 and 11 has the WebView2 Runtime already; where it is missing, setup downloads it from Microsoft, and Windows may ask for permission.

With Smart App Control on (Windows 11), Windows blocks programs without a certificate and offers no way round it. goodnet cannot be installed there yet.

To remove goodnet, use Settings > Apps in Windows. It asks whether your goodnet data should go too, and keeps it unless you say yes.

## Build from source

Requirements:

- Windows 10 or 11, x64
- PowerShell 7: `winget install --id Microsoft.PowerShell -e`
- [iyi 0.22.0](https://github.com/iyilang/iyi/releases/tag/v0.22.0), this version exactly: `Expand-Archive iyi-0.22.0-windows-x86_64.zip "$env:LOCALAPPDATA\Programs\iyi"`. The build finds it there; anywhere else its `bin` folder must be on the PATH
- Visual Studio Build Tools with "Desktop development with C++", which brings the C++ compiler and the Windows SDK: `winget install --id Microsoft.VisualStudio.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"`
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

goodnet runs in one copy for each user: a `build\goodnet.exe` started beside an installed goodnet that is open hands its address to that one. Both use the same data in `%LOCALAPPDATA%\goodnet`.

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

- Windows 10 and 11, x64 only. No sync between computers.
- Two pages side by side need room for 320 pixels each, at 100 % scaling. In a narrower window only the page in use shows, and both come back with the room. More than two at once are not possible, and an agent's own tabs always stand alone. Rewind brings back what was one of two as a tab of its own.
- "Guests are watching" hides names, not pages: a page you go to is seen, also one of your own that names something, and so is a tab's name when the mouse rests on it for a second. It is about goodnet's own window, not about other programs, a file window of Windows, a page's own notes, or a name that the page engine has filled into a sign-in field already.
- When the page you are not in asks for the camera, your location or the like, the question waits until you go to that page.
- No password manager of its own. Passwords are saved by WebView2: there is no list of them yet, no import and no export. A saved one can be used on its site, or deleted together with all the others. With "Save passwords" off nothing new is saved, but those saved before are still filled in until you delete them.
- The list of names does not come in the small window of a sign-in popup, nor in a frame inside a frame. In a frame it comes with a press of the mouse, not with the Down key. Where WebView2 has saved a password for the site, its own list comes instead.
- On a page of a site goodnet has a name for, WebView2 offers what you typed into other fields from the second press on, or as you type.
- WebView2's own box asks whether to save a password, in WebView2's look and words. It does not ask in the small window of a sign-in popup, though a saved password is filled in there.
- Web push notifications are not available in WebView2.
- A tab is louder than 100 % only where its page may have the sound: not for a video another site does not share, nor for protected ones. The volume card says so then. All of them can be turned down. A game or a synthesizer that is playing already when you first change its volume now and then needs a reload for it; the card says that too, and has the button.
- "Hide this part" is for the page itself: a frame in it goes as a whole, and not on goodnet's own pages, the Chrome Web Store, PDFs or files of your PC. When in doubt it hides nothing, so a part a site changed a lot can come back until you hide it again. A site that insists on showing a part again and again wins. The sound of a hidden frame of another site goes on.
- "What is new here?" looks at a page only when you open it: it does not watch pages for you. It compares texts, larger pictures and prices, on the page itself and not in frames in it. When in doubt it says nothing, so it can miss a small change, above all on your first visit after marking, when it does not know yet what changes there every day. Now and then a line stands beside something you would not call new.
- Native messaging is blocked, so extensions that need a desktop helper will not work.
- The frame speaks to screen readers through Windows' UI Automation. That is new: please [report](https://github.com/deAYS/goodnet/issues) what is missing or named badly.
- The installer and the program have no code signing certificate, so Windows warns before the first start (see [Install](#install)).
- The interface is in English only.

## Documentation

- [Architecture](docs/architecture.md)
- [Contributing](CONTRIBUTING.md)
- [Security policy](SECURITY.md)
- [Code of conduct](CODE_OF_CONDUCT.md)
- [Changelog](CHANGELOG.md)
- [Trademarks](TRADEMARKS.md)

## License

goodnet is licensed under the [Mozilla Public License 2.0](LICENSE). The code and the font of others in it keep their own licenses, which are in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt); what was changed in that code is in [third_party/README.md](third_party/README.md). The name "goodnet" and the logo are covered by [TRADEMARKS.md](TRADEMARKS.md).
