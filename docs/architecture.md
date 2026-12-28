# Architecture

How goodnet is put together, and what to know before you change it. The code is the reference.

## Processes

- **goodnet.exe** is the browser, written in iyi. It holds the windows, tabs, stores, settings and agent access.
- `goodnet.exe --mcp` is only a relay for an agent client. It opens no window and passes messages to the running browser.
- **wvshim.dll** is a C++ library from `native/wvshim`, built with CMake. It gives goodnet.exe a flat C API over the WebView2 COM interfaces, and does the work that is easier or only possible in C++.
- **WebView2 processes** are Microsoft Edge's Chromium engine, run by the Evergreen WebView2 Runtime. goodnet keeps one view for each live tab.
- Private windows use a second engine with its own data folder. An extension's popup is a second WebView2 in the environment of the normal profile.

## Modules

| Path | Role |
|---|---|
| `src/app` | The main window, message loop, commands, shortcuts, startup, handover of a second start to the running browser, window placement, the goodnet button and the app menu |
| `src/frame` | All that the frame draws: tab strip, toolbar, address box, menus, cards, the new tab page, the globe, icons and the palettes of each theme |
| `src/tabs` | Tab records and the tab list, each tab's own back and forward list, unloading, closed tabs and windows, the router for new windows, page dialogs |
| `src/nav` | Address parsing, and the rules that turn typed text into an address or a search |
| `src/suggest`, `src/search` | Address suggestions; the search engines and custom engines |
| `src/content` | The `goodnet://` pages: the scheme handler, message schemas and the bridge to the pages in `pages/` |
| `src/store` | History log, bookmarks, the visit recorder, clearing by time range, and import jobs that write into the stores |
| `src/session` | The session file, its keeper, the restore logic, and the filter that takes sign-in codes and passwords out of saved addresses. The names of such parameters are only in `url_filter.iyi` |
| `src/rewind` | Rewind's record of which tabs were open when: what may be written, the week it reads back, and the days and times of its line. The page is `src/frame/rewind_page` |
| `src/import` | Readers for Chromium and Firefox profile data, the copy step, and the import plan shown before anything is written |
| `src/permissions` | Permission requests, their kinds, and the decisions for each site |
| `src/downloads` | Download rows, the rules for risky files, and the actions on them |
| `src/extensions` | The Web Store install flow, update checks, manifests, unpacking and staging, toolbar buttons and popups |
| `src/settings` | The typed settings schema, `settings.json`, and the file swap that keeps a damaged file aside |
| `src/update` | The rules for goodnet's own updates: the signed manifest, trusted keys, versions and the daily check |
| `src/agent` | The MCP server, the named-pipe relay, agent tabs and their stage, the consent card and the agent tools |
| `src/web` | iyi bindings to `wvshim.dll` and the Win32 calls goodnet needs, in small `@[Unsafe]` modules |
| `src/ui` | The widget that hosts the page view inside the window |
| `native/wvshim` | The C++ shim: WebView2 environment, views and events; the `goodnet://` table; CRX3 verification and the Web Store fetch; default-browser registry keys; read-only SQLite copies through winsqlite3; the workers of the history and of Rewind's file |
| `third_party/kilim` | Vendored kilim (Apache-2.0) with goodnet's changes, listed in `third_party/README.md` |
| `third_party/iyi` | A patched iyi prelude (Apache-2.0). `build.ps1` copies the iyi standard tree and applies it |
| `pages/` | The bundled pages (settings, history, downloads, bookmarks, practice), their styles and scripts. They load no remote content |

## Two pages in one tab

- A pair is two ordinary tabs next to each other in the window's tab list. Both point to one `TabPair` (`src/tabs/tab.iyi`): which is left, how wide it is, and which was used last.
- Only `TabList` makes and ends pairs. Code that counts or shows entries of the strip asks for `TabList#places`.
- The active tab is the page in use, so the address box, find, zoom, the star and permissions ask for the active tab.
- `PagePane` (`src/tabs/page_pane.iyi`) is a place that shows a page: a child window, its rectangle and round corners, and its own `PageMover`.
- A page keeps its pane, so a pair can be made and ended without the page leaving the screen. `PageFrame` lays out both and the divider (`src/frame/layout.iyi`, `src/frame/pair_parts.iyi`).
- When both pages move, `native/wvshim/page_move.cpp` hangs their pictures in one DirectComposition scene, so the gap between them stays the same.
- While the user drags the divider or the sidebar's edge, the pages are such pictures too. Each site gets its real size once the mouse rests or lets go.
- Picture in picture goes to the video of the page in use, else to the other one (`TabPages#pip_away`). The requests of all windows wait in one line (`PictureLine`).
- The speaker is for the page that is heard, else for the one in use (`Tab#speaker_half`).
- Rewind and a page in full screen take the whole page area (`PageFrame#stand`). Rewind knows no pairs, only tabs.
- In `session.json` both tabs carry the same number (`pair`), and the left one its width (`share`). An older goodnet ignores both and opens two tabs.

## Peek

`Peek` (`src/app/peek.iyi`) shows the page of a link on a card. It is a tab with a `TabList` and a `TabPages` of its own, as the page of a popup window is. So the strip, the session, Rewind and agents never see it.

- `BrowserWindow` asks `front_tab` for the page the user is in (keyboard, reload, zoom, find, dialogs, permissions), and `active_tab` for the tab.
- A page's window lies over all that kilim draws. So the pages behind stand beside the window's edge while a peek is up (`TabPages#under=`).
- The frame draws a picture of them, the dimming and the card (`src/frame/peek_stage.iyi`, the `stage` of `PageFrame`). After a new size it asks the engine for a new picture (`Page.captureScreenshot`).
- A peek starts from the page's request for a new window. The shim says whether the click had Shift alone (`wv_new_window.shift`), and never says so for a press an agent sent.
- `NewWindowRouter` answers `Route::Peek`, or `Route::BrowserWindow` if the setting says so. Only `http` and `https` addresses are peeked at.
- "Keep as tab" hands the view to the window's `TabPages` without a navigation.
- The visit goes into the history after five seconds in view, or when the page is kept (`TabPages#record_shown`).
- Showing another tab hides and mutes the peek. Closing, unloading or moving its tab ends it, and so does a link that turns out to be a download.
- Escape comes to goodnet first. If the page says it has a dialog, a popover or a menu open, the key goes to the page and the card stays.

## Threading

- One UI thread runs kilim's message loop. Every WebView2 callback arrives there, through function pointers registered at start-up. So iyi code that touches UI state runs on one thread.
- Slow work runs on other threads and hands its results back: writes to the history log and bookmarks, import jobs, extension update checks and downloads, and the agent pipe.
- Rewind hears of tab changes on the UI thread and only arms a timer. Seconds later it compares the open tabs with those written last, and hands the difference to a worker in the shim (`native/wvshim/rewind.cpp`), which owns the file.
- When Rewind opens, that worker reads the week. The page waits for it for less than a frame.
- kilim's frame clock runs only while a tween is live, at the display's refresh period. After a stall longer than a few frames the tween jumps to its end, so animation never delays input.

## Data

goodnet's data is in `%LOCALAPPDATA%\goodnet\`. The roaming profile is not used, except that an older `settings.json` under `%APPDATA%\goodnet\` is moved once into the local folder.

| Path | Contents |
|---|---|
| `settings.json` | Changed settings only. Unknown keys are kept when the file is written. A damaged file is set aside as `.bad` |
| `session.json` | Normal windows and their tabs in order: addresses, titles, pins, pairs, and the last places of each tab's back and forward list. It has a backup |
| `state.json` | Window places, for each monitor and DPI |
| `data\` | The history log, `bookmarks.json` and the files below |
| `data\rewind.log` | Which tabs were open when: a header, then one checked block for each moment something changed, with only what changed. Today and the six days before, at most 4 MB, the oldest go first. A damaged block is left out, and a file of another version is begun anew. Taking something out writes a new file and leaves no copy |
| `data\names.json` | User names and mail addresses for each site |
| `data\volumes.json` | The volumes kept for sites, with the days they were set and used |
| `data\hidden_parts.json` | The hidden parts of pages: site, name, the signs each is known by, the days it was hidden and last found |
| `data\page_news.json` | The pages marked for what is new: address, days, hashes of their texts |
| `extensions\` | Installed extensions, one folder for each ID and version, read-only after unpacking; `staging\` and `index.json` |
| `WebView2\` | The profile of the normal page engine |
| `update\` | A downloaded and checked update, kept until it is installed |
| `logs\goodnet.log` | The log file. Nothing in it is sent anywhere |
| `crash.log` | Written when goodnet stops on an internal error. It holds no address, title or page content |

- An import copies the source files into a folder under `data\` while it runs, and deletes the copy when it ends.
- A private window's folder is under the temp folder. It is deleted when the engine stops, or at the next start after a crash.
- Agent tabs use a throwaway profile in the temp folder, opened in InPrivate mode. It is deleted when the session ends.
- Sessions store only web addresses. Private tabs, agent tabs, and what is typed into a page or the address box are never saved.
- Rewind uses the same filter, and keeps only what the history keeps. With history off it has no file, and a cleared span or a removed page is taken out of it.
- A tab that still shows a removed page stays out of Rewind until the page is visited again, also after a restart (by a hash of the address in the file).

## Security model

### goodnet's own pages

- The `goodnet://` scheme answers only from a table compiled into goodnet, never from a path in the URL, and only to a goodnet page. Web pages and extensions cannot open `goodnet://` addresses, and extensions never run there.
- Every response has a strict Content-Security-Policy: no inline script or style, no remote content, no frames.
- A message counts only from the main frame, with an exact origin match and the token of the current navigation. Messages carry IDs, never paths.
- Each page has its own list of message types. Each type has a schema with limits on fields, size and rate.

### Extensions, updates and files

- Only CRX3 packages from the Chrome Web Store are accepted. The developer key must come from the verified header and match the extension ID, and the Store's publisher proof is always required.
- Only RSA keys of 2048 to 4096 bits and ECDSA P-256 keys are accepted. Archives with path traversal, absolute paths, drive letters or links are refused, and size limits apply.
- A package is unpacked into staging and then renamed into place. Native messaging is blocked.
- goodnet takes an update only if its manifest has a valid Ed25519 signature from a key built into goodnet, the version is newer, and the installer's size and SHA-256 match. A download that fails a check is deleted.
- Themes are built in. A setting names one, and only known names are accepted.
- Import reads a fixed list of browser files: History, Bookmarks and, for Chromium browsers, Favicons. Each is copied first, with its journal and sidecar files, and only the copy is read.
- Passwords, cookies, payment and address data, and the keys that open them, are never opened.
- Default browser registration writes HKCU keys only, and never the user's own choice key.
- Downloads from the web carry the Mark of the Web. A risky file opens only after the user confirms.

### Site icons

WebView2 gives an icon of 16 pixels at most. For a site with no larger one kept, the first visit in a run loads the best icon the page declares (or `/favicon.ico`), through the page's own network and without cookies. The new tab, History, Bookmarks and suggestions use it. A private window and an agent's tab load and keep none.

### Agent access

- It is off until the user turns it on, and each connection asks the user first.
- The named pipe accepts only the same Windows user, in the same session, at goodnet's own integrity level or above. So a goodnet that runs as administrator serves no normal program.
- An agent sees only the tabs it opened and the tabs the user shares with it. Its own tabs use a throwaway profile.
- A shared tab has the user's sign-ins, so it is the agent's only while it shows the site it was shared on.
- The agent's own tabs reach this PC and its network only if the user ticked that on the card. Their engine connects only through a small proxy in `native/wvshim/agent_net.cpp`, on 127.0.0.1 and for that engine only.
- The proxy looks a name up once, judges the addresses it gets, and connects to one it judged. So a public name that stands for a local address does not get past, nor one that changes what it stands for.
- Local are the private and link-local ranges, also as IPv4 inside IPv6, this PC's own addresses and those of its network. The proxy follows the user's proxy settings as they are at each connection.
- Page text and snapshots are marked as untrusted content. No tool runs arbitrary page script.
- The agent cannot type into password or payment fields. A form with payment fields or a password needs the user's yes each time.

### Passwords and agents

- Only the pages an agent can see carry a small script (`src/agent/page_guard.iyi`), from the first document or from the moment the user shares the tab.
- The script remembers which fields are or were password fields, also when the page shows one in plain text, and tells goodnet what they hold. That is kept in memory only, while an agent can see the tab.
- All that a tool says of a page goes through `src/tabs/secrets.iyi`. It takes those values out of addresses, titles, text, console lines and dialogs.
- Fields that hold a password, or that the engine filled in, are listed without their value. In a picture they show dots, and an element with the password in its text shows nothing.
- What the agent wrote itself it is told back as it is, so that it cannot test guesses.

Limits:

- A page that wants an agent to have a password can give it in other forms.
- A field in a closed shadow tree is known only while it is a password field, or by its name.
- A password that is a plain word, or shorter than four characters, is hidden in fields and addresses but not in the page's text, where the gap would tell it.

### When an agent would send a password

- Before a click or a key, goodnet looks at the form that would be sent (`SEND_FN`, `send_at` and `active_send` in `src/agent/actions.iyi`). It asks the user when the form has payment fields or a password field that is not empty.
- For what a page's script sends, `src/agent/page_sends.iyi` looks at the requests of the page and its frames for 6 s after each action of the agent (DevTools' `Fetch`).
- A request with the value of a password field in its address or body waits for the user. Every other goes on at once, and a press of the user's own ends the look.
- This is on only in a tab whose fields hold or held a password, and when a page that came from a sent form is loaded again.
- "Allow once" counts for that action. A no aborts the request, so the page stays as it was, and tells the agent.
- Not seen: a password the page has changed first (encrypted, hashed) outside its form, a number of up to three digits, and what a service worker, a socket or a new window sends.

### Saved passwords and forms

- They are the page engine's (`ICoreWebView2Profile6`), in the normal profile only. Private and agent profiles have both off, whatever the settings say.
- If `settings.json` cannot be read, both are off until the user chooses. In a damaged file each choice that can still be found counts, and a lost one is written as off, so the next start does not take the default.
- The engine's box that asks to save a password is a window of its own. goodnet can only turn it off.
- That box is put on the nearest screen even when the page is off the screen. So in quiet mode (the tests) both are off unless a test asks (`WebEnv.boxes=`).
- In a test build `native/wvshim/keep_off.cpp` also keeps every window the engine makes by itself off the displays, a video's picture above all.

### Names used on sites

The rules are in `src/tabs/sign_in.iyi`, the file in `src/store/site_names.iyi`, and the list with the desk behind it in `src/frame/names_list.iyi`.

- The engine tells of no field, so a part of the script in every page does (`native/wvshim/names_script.h`, in `busy_script`). It looks at nothing until the user presses or types.
- Pages of a private window and of an agent do not have it (`make_view`).
- It tells what stands in the field for the name, never what is in a password field. The two are compared in the page.
- A name is kept once its sign-in went through: goodnet asks the page twice, a second apart, whether the same fields are still there. The name of a first step waits in memory for its password.
- An error status, the same fields in a new document, or the user going on in the same form mean that it failed.
- The page must not learn whether goodnet knows a name. goodnet hears the same either way and says nothing back, and the list takes neither the focus nor a size from the page.
- The keys of the list are taken in the engine's key event. A page that watches the mouse does see it leave for the list.
- The name chosen goes in by the editing command (`insertText`), which gives a trusted `input` event.
- Only one list shows. goodnet's stays away where the engine filled in a saved password or has a window of its own at the field.
- The engine's form filling rests while the page in use is of a site with names, until the user goes into another field. Else it would offer names from any site.
- A tab an agent can see (`tab.secrets`) has no list, and nothing is kept from it.

### Private windows and telemetry

- Private windows keep no history or sign-ins.
- goodnet sends nothing about its use. The page engine's Microsoft Defender SmartScreen is on: it checks addresses and downloads with Microsoft ([README](../README.md#privacy)).

## Guests are watching

`src/app/guests.iyi` holds one switch for the whole program, in memory only. Whatever draws a name, an icon or an address of the user's asks `Guests.on?` as it draws.

`GoodnetApp#turn_guests` sets it and tells every window (`BrowserWindow#follow_guests`), which closes what may show a name and draws anew.

- `StripTab#veil` turns the icon and the title of a tab that is not shown into plain shapes. The bar's width comes from the tab's number, never from its title. A screen reader still hears the names.
- A pair that is shown is one widget, so both its pages keep their icons.
- The suggester finds only what was typed and does not ask the store, and menus leave their lists out.
- The frame covers history, downloads, bookmarks and settings (`src/frame/guests_cover.iyi`). The page under the cover is not told and not reloaded.
- `TabPages#silent?` decides on sound. Only pages in view are heard, in windows that are not minimized, and a tab in a call. The tab's own mute and volume are not touched.
- `window_title` says "goodnet" for the task bar and Alt+Tab. Windows keeps the last picture of a minimized window, so it is told to show the icon until the window is up again (`plain_preview`).
- A script reports when `getDisplayMedia` gave the page a stream (`WV_EVENT_SCREEN_SHARED`), and the app offers to hide the names.

`tests/app/guests_places_test.iyi` gives everything a telling name, opens every place with and without guests, and reads what is drawn. Add a new place that shows something of the user's to its list.

## A tab's volume

WebView2 can only mute a view, so a script in the page does the rest. The head of `native/wvshim/volume_script.h` explains it. A tab at 100 % has no script: the shim adds it when the user picks another volume, and takes it away again.

- Up to 100 %, each media element's own volume is turned down. The page still reads and sets its own.
- Above 100 %, the element's sound is taken with `captureStream`, made louder in an audio context of the script's, and held under full scale by a limiter.
- The engine refuses this for sound the page may not read, such as protected media or another site's. Then the tab ends at 100 % and its card says why.
- The element is turned down only once the louder sound arrives, and gets its own back when that stops, so the page is not silent for it.
- What a page plays through Web Audio goes through a gain in front of the end of its graph.
- Sound that was there before the script has to be found once. DevTools names the media elements (`Media.enable`). For Web Audio the script goes through what the page can reach, 4 ms at a time (`volume_step` in `wvshim.cpp`, `seek` in the script).
- The engine's own search (`Runtime.queryObjects`) stops the page for 13 ms for each MB of its heap. So it is used only below 3.5 MB.
- When the page is heard while all the script knows of has been silent for 2.6 seconds, the tab goes back to 100 %, and its card offers a reload.
- At 0 % the engine mutes the page as well, so that is always silence.
- The host calls the page's script by a random name that the page cannot find (`ear` in `wvshim.cpp`).
- A volume belongs to the tab and the site it was set on (`src/tabs/tab_volume.iyi`). Another site is at 100 %, or at what `src/store/site_volumes.iyi` keeps for it. Views of agents refuse a volume.

## Hidden parts of pages

"Hide this part" has one script, explained at the head of `native/wvshim/hide_script.h`. The store (`src/store/hidden_parts.iyi`), the bar (`src/frame/hide_bar.iyi`) and the list (`src/frame/hidden_list.iyi`) do not know how it works.

- A part is known by signs, not by a selector: its id, the names a person wrote, the site's own elements and attributes, its title or first words, what is built into it, and the landmark it is in.
- A sign weighs less the more of the page has it. A thing is the part when it has about half of the weight, and clearly more than anything else on the page had when the rule was made. In doubt nothing is hidden.
- A paid entry of a list means all paid entries. Any other entry means only itself.
- The shim has the rules by site (`wv_hide_rules`), in one book for the normal windows and one for each private window.
- As a navigation to such a site starts, the shim gives the engine the script for the next document (`Page.addScriptToEvaluateOnNewDocument`, in an isolated world). A site without rules gets no script.
- The script watches with a `MutationObserver`, which runs before the next frame, and sets `display: none !important` on the part. A box that comes in pieces is held back until it is whole.
- The page can see that style and nothing else of goodnet's. One that takes it off again at once wins after some rounds, as it would hang otherwise.
- The main part, the only heading, and most of the text or of what is in view must stay. This is judged when the part is chosen and again on each page. What lies over the page may be large.
- With a dialog go the sheet behind it and the lock that keeps the page from scrolling (`overflow`, a fixed body, `inert`, and the engine's own modal state).
- While the user chooses, the edge and the sheet that takes the mouse are goodnet's own windows over the page (`src/app/page_cover.iyi`). So the page hears of no press.
- Agents have none of it in their own tabs. In a shared tab they read what the user sees, and are not told that something is hidden.

## What is new on a page

"Tell me what is new here" has one script, explained at the head of `native/wvshim/news_script.h`. The store is `src/store/page_news.iyi`, the words are in `src/tabs/tab_news.iyi`, the card in `src/frame/news_card.iyi`.

- A mark is what is left of one text of the page: 17 letters, made with a number of this page's own. The text cannot be had from it.
- It holds a hash of the text, one with all numbers alike, one of its place, and five letters that texts which are alike share.
- A page has at most 700 whole marks and 4000 short ones, 1 to 3 KB for most.
- New is what is not among the marks, wherever it stands. So text that only moved is not new.
- Text that stands where a mark is gone counts as changed when it is like it. A difference in numbers alone counts for prices, versions, hours and in sentences.
- A place that has something else on each visit, or changes by itself while the page is open, is told no more. In doubt nothing is told.
- A visit goes on while the user is back within half an hour. What was in view for two seconds is known by the next one, if the user was there for fifteen seconds in all. The rest stays new, for three visits at most.
- The page gets the script after it has loaded, in an isolated world, and only if its address is marked. `news_key` makes the pages of a thread one.
- The script changes nothing in the page. The lines are a window of goodnet's own over it (`src/app/page_cover.iyi`), and the keys go to the card of the page in use.
- Private windows have no store, so nothing is offered or looked up there. The shim refuses views of agents, and an agent in a shared tab is not told that a page is marked.

## Motion

Motion is Full, Reduced or Off, and follows Windows' animation setting by default. Reduced keeps only short fades. Off makes every change instant. Changes use kilim's clock and tweens.

## What a page can tell

A page should not see which browser made of WebView2 it is in. goodnet's scripts take the functions they need before a script of the page runs, and put no name into its window.

The last of them takes `chrome.webview`, which Edge does not have, away from every web page (`key_script` in `native/wvshim/wvshim.cpp`). `tests/app/plain_window_test.iyi` checks this in a page, its frames and a window it opens.

What a page can still see, and why:

- WebView2 names itself: `navigator.userAgentData.brands` and the `Sec-CH-UA` header have "Microsoft Edge WebView2" beside "Microsoft Edge". This is true of every program with WebView2.
- A window that a page opens has `EmbeddedBrowserWebView` until its view is ready. That too is the engine's.
- The engine knows the `goodnet:` scheme as an address with a host, so `new URL('goodnet://settings').origin` is not `null`. goodnet's own pages are told apart by that origin.
- Some functions have lost their name: a `Proxy` reads `function () { [native code] }`. These are `click()` and the calls that ask for a camera, a screen, a device, a connection, a picture-in-picture window or a file.
- goodnet has no other way to know that a page uses them, and would unload or miss it.
- In a tab whose volume was changed, `volume`, `play`, `attachShadow` and Web Audio's `connect` and `disconnect` are such functions too.
- The page's icon is asked for again in full size, so `performance.getEntriesByType('resource')` has it (see [Site icons](#site-icons)).
- A tab an AI agent acts in has file pickers that answer as if the user had closed them, and a line on the console that says so.
- The Chrome Web Store has goodnet's button on it (`native/wvshim/store_button.h`). No other site has.

## Build outputs

| Output | Made by |
|---|---|
| `build\goodnet.exe`, `build\wvshim.dll` | `build.ps1 -Release` |
| `build\test\` | `build.ps1 -Test`, a separate build with test seams that the normal build does not include |
| `build\goodnet-setup-<version>.exe` and its `.sha256` file | `build.ps1 -Package`, which runs Inno Setup on `installer\goodnet.iss` |

Git ignores the `build\` folder.
