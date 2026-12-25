# Architecture

This is an overview of how goodnet is put together. The code is the reference; this page explains the parts and how they meet.

## Processes

- **goodnet.exe** is the browser, written in iyi. It holds the windows, tabs, stores, settings and agent access. Started with `--mcp`, it is only a relay for an agent client: it opens no window and passes messages to the running browser.
- **wvshim.dll** is a C++ library built from `native/wvshim` with CMake. It exposes a flat C API over the WebView2 COM interfaces and does the work that is easier or only possible in C++. goodnet.exe loads it.
- **WebView2 processes** are Microsoft Edge's Chromium engine, run by the Evergreen WebView2 Runtime. goodnet keeps one view per live tab. Private windows use a second engine with its own data folder. An extension's popup is a second WebView2 in the same environment as the normal profile.

## Modules

| Path | Role |
|---|---|
| `src/app` | The main window, message loop, commands, shortcuts, startup, handover of a second start to the running browser, window placement, the goodnet button and the app menu |
| `src/frame` | Everything the frame draws: tab strip, toolbar, address box, menus, permission and other cards, the new tab page, the globe, icons and the palettes of each theme |
| `src/tabs` | Tab records and the tab list, each tab's own back and forward list, unloading of tabs, closed tabs and windows, the router for new windows, page dialogs |
| `src/nav` | Address parsing and the rules that turn typed text into an address or a search |
| `src/suggest`, `src/search` | Address suggestions, and the search engines and custom engines |
| `src/content` | The `goodnet://` pages: the scheme handler, message schemas and the bridge to the pages in `pages/` |
| `src/store` | History log, bookmarks, the visit recorder, clearing by time range, and import jobs that write into the stores |
| `src/session` | The session file, its keeper, the restore logic, and the filter that removes sign-in codes and passwords from saved addresses: the names of such parameters are in `url_filter.iyi` alone |
| `src/rewind` | Rewind's record of which tabs were open when: the keeper that decides what may be written, the week it reads back, and the days and times of its line. The page itself is `src/frame/rewind_page` |
| `src/import` | Readers for Chromium and Firefox profile data, the copy step, and the import plan shown before anything is written |
| `src/permissions` | Permission requests, their kinds, and the per-site decisions |
| `src/downloads` | Download rows, the rules for risky files, and the actions on them |
| `src/extensions` | The Web Store install flow, update checks, manifests, unpacking and staging, toolbar buttons and popups |
| `src/settings` | The typed settings schema, `settings.json`, and the file swap that keeps a damaged file aside |
| `src/update` | The rules for goodnet's own updates: the signed manifest, trusted keys, versions and the daily check |
| `src/agent` | The MCP server, the named-pipe relay, agent tabs and their stage, the consent card and the agent tools |
| `src/web` | iyi bindings to `wvshim.dll` and the Win32 calls goodnet needs, kept in small `@[Unsafe]` modules |
| `src/ui` | Helpers that host the page view inside the window |
| `native/wvshim` | The C++ shim: WebView2 environment, views and events; the `goodnet://` table; CRX3 verification and the Web Store fetch; default-browser registry keys; read-only SQLite copies through winsqlite3; the history worker; the worker of Rewind's file |
| `third_party/kilim` | Vendored kilim (Apache-2.0) with goodnet's changes, listed in `third_party/README.md` |
| `third_party/iyi` | A patched iyi prelude (Apache-2.0). `build.ps1` copies the iyi standard tree and applies it |
| `pages/` | The bundled pages (settings, history, downloads, bookmarks), their styles and scripts. They load no remote content |

## Two pages in one tab

A pair is two tabs that stand in one place of the strip. Both stay ordinary tabs in the window's tab list, next to each other, and both point to one `TabPair` (`src/tabs/tab.iyi`): which is left, which is right, how wide the left one is, and which was used last. Only `TabList` makes and ends pairs. The active tab is the page in use, so whatever asks for the active tab, such as the address box, find, zoom, the star or a permission, means that page. What counts or shows entries asks for `TabList#places` instead.

`PagePane` (`src/tabs/page_pane.iyi`) is a place of the window that shows a page: a child window, its rectangle and round corners, and its own `PageMover`. A window has one, and makes a second when two pages are first in view. A page keeps the pane it is in, so a pair can be made and ended without a page leaving the screen. The frame lays both out with the divider between them (`PageFrame` in `src/frame/layout.iyi`, `src/frame/pair_parts.iyi`).

When both pages move, `native/wvshim/page_move.cpp` hangs their pictures in one DirectComposition scene and starts them at one time, so the gap between them stays what it is in every picture. While the mouse pulls the divider, or the sidebar's edge beside two pages, the pages are such pictures too, and what is said of both is shown at once. Each site is then laid out a step wider ahead of the divider, not anew for each move of the mouse, and as it is seen once the mouse rests or lets go.

What there is one of for both is decided in one place each: the small window with a video goes to the page that was in use, else to the other one (`TabPages#pip_away`; all requests stand in the line of `PictureLine`), and the speaker is for the page that is heard, else for the one in use (`Tab#speaker_half`). Rewind and a page in full screen have the whole page area: the frame then stands for the page in use alone (`PageFrame#stand`). Rewind itself knows no pairs, only tabs.

In `session.json` the two tabs carry the same number (`pair`), and the left one its width (`share`). An older goodnet does not know these words and opens two tabs next to each other.

## A look at a link

`Peek` (`src/app/peek.iyi`) is the page of a link on a card over the page it is on. It is a tab in all but the strip: it is in a `TabList` and a `TabPages` of its own, as the page of a popup window is, so the strip, the session, Rewind and an agent, which go by the window's list, never see it. `BrowserWindow` asks `front_tab` where the page the user is in is meant (the keyboard, reload, zoom, find, dialogs, permissions) and `active_tab` where the tab is.

A page's window lies over all that kilim draws, so the pages behind stand beside the window's edge while a peek is up (`TabPages#under=`), where the engine goes on drawing them, and the frame draws a picture of them, the dimming and the card (`src/frame/peek_stage.iyi`, the `stage` of `PageFrame`). The picture is what Windows had of the page as the card came; after a new size the engine is asked for one (`Page.captureScreenshot`). The page of the link has a window again, at its place on the card.

- The way in is the page's request for a new window. The shim's click report says whether the click had Shift alone (`wv_new_window.shift`), and never for a press an agent sent; `NewWindowRouter` answers `Route::Peek`, or `Route::BrowserWindow` where the setting says so. Only `http` and `https` addresses are peeked at.
- "Keep as tab" hands the view to the window's `TabPages`, as a tab that goes to another window is, with no navigation.
- The history's recorder is given to its pages after five seconds in view, or when it is kept (`TabPages#record_shown`).
- Another tab shown hides and mutes it; its tab closed, unloaded or moved away ends it. A link that turns out to be a download has no page, and the card goes by itself.
- Escape comes to goodnet first. When the page says it has a dialog, a popover or a menu of its own open, the key is given to it and the card stays.

## Threading

- One UI thread runs kilim's message loop. Every WebView2 callback arrives there. The shim forwards each callback to iyi through a function pointer registered at start-up, so iyi code that touches UI state runs on one thread.
- Slow work runs off the UI thread: writes to the history log and bookmarks on workers, import jobs, extension update checks and package downloads, and the agent pipe. Their results are handed back to the UI thread.
- Rewind hears of tab changes on the UI thread and only arms a timer. Seconds later one look compares the tabs there are with those written last and hands the difference to a worker in the shim (`native/wvshim/rewind.cpp`), which owns the file. When Rewind opens, that worker reads and unpacks the week, and the page waits for it for less than a frame.
- kilim's frame clock runs animation frames at the display's refresh period, and only while a tween is live. A stall longer than a few frames jumps the tween to its end, so animation never delays input.

## Data

goodnet's data is in `%LOCALAPPDATA%\goodnet\`. The roaming profile is never used, except that an older `settings.json` under `%APPDATA%\goodnet\` is moved once into the local folder.

| Path | Contents |
|---|---|
| `settings.json` | Changed settings only. Unknown keys are kept when the file is written. A damaged file is set aside as `.bad` |
| `session.json` | Normal windows and their tabs in order: addresses, titles, pins, which two stand in one place, and the last places of each tab's back and forward list. It keeps a backup |
| `state.json` | Window places, per monitor and DPI |
| `data\rewind.log` | Which tabs were open when, for Rewind: a header, then one checked block for each moment something changed, with only what changed. Today and the six days before it, at most 4 MB, the oldest go first. A block that is cut off or damaged is left out; a file of another version is begun anew. Whatever takes something out writes a new file and leaves no copy |
| `data\` | The history log, `bookmarks.json`, `volumes.json` (the volumes kept for sites, with the days they were set and used), `hidden_parts.json` (the parts of pages the user has hidden: site, name, the signs each is known by, the days it was hidden and last found), `page_news.json` (the pages the user is told on what is new: address, days, hashes of their texts), and other store files. An import copies the source files into a folder here while it runs, and deletes the copy when it ends |
| `extensions\` | Installed extensions, one folder per ID and version, read-only after unpack; `staging\` and `index.json` |
| `WebView2\` | The profile of the normal page engine |
| `update\` | A downloaded and checked update, kept until it is installed |
| `logs\goodnet.log` | The log file. Nothing in it is sent anywhere |
| `crash.log` | Written when goodnet stops on an internal error. It holds no address, title or page content |

Private windows use a folder under the temp folder. It is deleted when the engine stops, and a folder left by a crash is deleted at the next start. Agent tabs use a throwaway profile in the temp folder, opened in InPrivate mode, and it is deleted when the session ends.

Sessions store only web addresses. Private tabs, agent tabs and anything typed into a page or the address box are never saved. Rewind keeps to the same filter, and to what history keeps: with history off it has no file, a cleared span and a removed page are taken out of it, and a tab that still shows such a page stays out, over a restart too (by a hash of the address in the file), until the page is visited again.

## Security model

- **Content pages.** The `goodnet://` scheme answers only from a table compiled into goodnet, never from a path taken from the URL. A request is answered only when it comes from a goodnet page. Every page response carries a strict Content-Security-Policy: no inline script or style, no remote content and no frames. A message counts only from the main frame, with an exact origin match. Each page has its own list of message types, and each type has a schema with limits on fields, size and rate. A token is issued per navigation, so a page from an earlier navigation cannot send. Messages carry IDs, never paths.
- **Web pages and extensions** cannot open `goodnet://` addresses. Extensions never run on goodnet's own pages.
- **Extensions.** Only CRX3 packages from the Chrome Web Store are accepted. The developer key must come from the verified header and must match the extension ID, and the Store's publisher proof is always required. Only RSA keys of 2048 to 4096 bits and ECDSA P-256 keys are accepted. Archives with path traversal, absolute paths, drive letters or links are refused, and size limits apply. A package is unpacked into staging and then renamed into place. Native messaging is blocked.
- **Themes** are built in. A setting names one, and only known names are accepted.
- **Updates.** goodnet takes an update only when its manifest carries a valid Ed25519 signature from a key built into goodnet, the version is newer than the running one, and the installer's size and SHA-256 match the manifest. A download that fails a check is deleted.
- **Site icons.** WebView2 gives an icon of 16 pixels at most. For a site with no larger one kept, the first visit in a run loads the best icon the page declares (or `/favicon.ico`) through the page's own network, without cookies, and keeps it for the new tab, History, Bookmarks and suggestions. A private window and an agent's tab load and keep none.
- **Import** reads a fixed list of browser files: History, Bookmarks and, for Chromium browsers, Favicons (the site icons, kept as the shortcut icons; Firefox's icons are not read). Passwords, cookies, payment and address data, and the keys that open them are never opened. Each file is copied first, with its journal and sidecar files, and only the copy is read.
- **Default browser** registration writes HKCU keys only, and never the user's own choice key.
- **Downloads** from the web carry the Mark of the Web. A risky file opens only after the user confirms.
- **Agent access** is off until the user turns it on. The named pipe accepts only the same Windows user, in the same session, at goodnet's own integrity level or above: a goodnet that runs as administrator serves no normal program. Each connection asks the user first. An agent sees only the tabs it opened and the tabs the user shares with it, its own tabs use a throwaway profile, and a shared tab, which has the user's sign-ins, is the agent's only while it shows the site it was shared on. Its own tabs reach this PC and its network only if the user ticked that on the card. The engine of those tabs makes no connection itself: everything goes through a small proxy in `native/wvshim/agent_net.cpp`, on 127.0.0.1 and for that engine only. It looks a name up once, judges the addresses it gets (private and link-local ranges, IPv6 with IPv4 inside it, this PC's own addresses and those of the network it is on) and connects to one it judged, so neither a public name that stands for a local address nor one that changes what it stands for gets past. It follows the user's proxy settings as they are at each connection. Page text and snapshots are marked as untrusted content. The agent cannot type into password or payment fields, and a form with payment fields, or with a password in it, needs the user's confirmation each time. No tool runs arbitrary page script.
- **Passwords and agents.** The pages an agent can see, and no others, carry a small script of goodnet's from the first document on, or from the moment the user shares the tab (`src/agent/page_guard.iyi`). It remembers which fields are or were password fields, so one that is switched to plain text stays one, and tells goodnet what they hold; that is kept in memory only, for as long as an agent can see the tab. Everything a tool says of a page goes through `src/tabs/secrets.iyi`, which takes those values out of addresses, titles, text, console lines and dialogs; fields that hold a password, or that the engine filled in, are listed without their value; for a picture they show dots and an element with the password in its text shows nothing. Limits: a page that wants an agent to have a password can give it in other forms, a field in a closed shadow tree is known only while it is a password field or by its name, and a password that is a plain word or shorter than four characters is hidden in fields and addresses but not in the page's text, where the gap would tell it. What the agent wrote itself it is told back as it is, so a list of guesses is not answered.
- **An agent that would send a password** is stopped twice. Before a click or a key goodnet looks at the form that would be sent, by its button, a label, what stands at the point of the click or the field that has the focus (`SEND_FN`, `send_at` and `active_send` in `src/agent/actions.iyi`), and asks when it has a password field that is not empty or payment fields. For what a script of the page sends, `src/agent/page_sends.iyi` has DevTools (`Fetch`) hold back the requests of the page and its frames for 6 s after each action of the agent: one with the value of a password field in its address or body waits for the user, every other goes on at once, and a press of the user's own ends it. That is on only in a tab whose fields hold or held a password, and for a page that came from a sent form when it is loaded again, which the engine would send again. "Allow once" counts for that action. A no aborts the request, so the page stays as it was, and tells the agent. Limits: a password the page has changed first (encrypted, hashed) on a way other than its form, a number of up to three digits, and what a service worker, a socket or a new window sends are not seen.
- **Saved passwords and forms** are the page engine's (`ICoreWebView2Profile6`), in the normal profile only; private and agent profiles have both off, whatever the settings say. A start that cannot read `settings.json` turns both off until the user chooses: where the file is damaged, each choice that can still be found in it counts, and one that is lost is written as off, so the next start does not take the default. The engine's box that asks to save a password is a window of its own, owned by goodnet's window; goodnet can turn it off and nothing else. It is put on the nearest screen even when the page is off the screen, so in quiet mode (the tests) goodnet leaves both off unless a test asks (`WebEnv.boxes=`). In a test build `native/wvshim/keep_off.cpp` also keeps every window the engine makes by itself off the displays, a video's picture above all: it is moved away and made see-through as it is made.
- **Names used on sites** (`src/tabs/sign_in.iyi` the rules, `src/store/site_names.iyi` the file, `src/frame/names_list.iyi` the list and the desk behind it). The engine tells of no field, so a part of the script that is in every page (`native/wvshim/names_script.h`, in `busy_script`) does. It adds no listener and looks at nothing until the user presses or types; only a document whose field for a name or a password the user goes into gets further ones. Pages of a private window and of an agent do not have it (`make_view`). It tells what stands in the field for the name, never what is in a password field: the two are compared in the page. A name is kept once its sign-in went through: after a form was sent, Enter, or a press on a button, goodnet asks the documents of the page twice, a second apart, whether the same fields are still there; an error status, the fields in a new document, or the user going on in the same form end it. The name of a first step waits in memory for its password. The page cannot tell whether there is a name: the same is told to goodnet either way and nothing is said back, the list is a window that takes neither the focus nor a size from the page, Up, Down and Escape are taken in the engine's key event, and what goodnet says to its script is stopped before a listener of the page. A page that watches the mouse sees it leave for the list. The name chosen goes in by the editing command (`insertText`), which gives a trusted `input` event. Only one list shows: it stays away where the engine filled in a saved password or has a window of its own at the field, and the engine's general form filling, which offers what was typed under a field of the same name on any site, rests while the page in use is one of a site with names, until the user goes into another field. A tab an agent can see (`tab.secrets`) has no list, and nothing is kept from it.
- **Private windows** use their own engine and keep no history or sign-ins. Their data folder is deleted when the engine stops.
- **No telemetry.** goodnet sends nothing about its use. The page engine's own Microsoft Defender SmartScreen is on: it checks addresses and downloads with Microsoft (README, Privacy).

## Guests are watching

`src/app/guests.iyi` holds one switch for the whole program, in memory only. It keeps nothing back for later and changes nothing the user has: whatever draws a name, an icon or an address of the user's asks `Guests.on?` as it draws or lists, so the end of it is the switch going back. `GoodnetApp#turn_guests` sets it and tells every window (`BrowserWindow#follow_guests`), which closes what is up and may show a name, and draws anew.

- Tabs: `StripTab#veil` turns the icon and the title of a tab that is not shown into plain shapes, in both strips and under a drag. How wide the bar is comes from the tab's number, never from its title. A pair that is shown is one widget, so both its pages keep their icons. A screen reader still hears the names.
- Lists: the suggester finds nothing but what was typed and does not ask the store, menus leave their lists out, and history, downloads, bookmarks and settings are covered by the frame (`src/frame/guests_cover.iyi`) as a page that crashed is: the page under it is not told, not reloaded and not seen.
- Sound: `TabPages#silent?` is where a mute of the user's, a look at a page and guests come together. Only the pages in view of windows that are not minimized are heard, and a tab in a call: who shares the screen from one and shows another tab must go on hearing the others. The tab's own mute and volume are not touched.
- The task bar and Alt+Tab: `window_title` says "goodnet". Windows keeps the last picture of a minimized window, which may show names, so it is told to show the icon (`plain_preview`) until the window is up again.
- Sharing the screen: the script that tells what a page uses reports when `getDisplayMedia` gave the page a stream (`WV_EVENT_SCREEN_SHARED`), and the app offers to hide the names.

`tests/app/guests_places_test.iyi` gives everything a telling name, opens every place without guests and with them, and reads what is drawn. A new place that shows something of the user's belongs in its list.

## A tab's volume

WebView2 can only mute a view, so a script in the page does the rest (`native/wvshim/volume_script.h`). A tab at 100 % has none: the shim adds it to the documents of a view (from their start, or in the middle) when the user picks another volume, and takes it away again.

- Up to 100 % each media element's own volume is turned down, while the page goes on reading, setting and hearing of the one it set.
- Above that, what an element plays is taken with `captureStream`, made louder in an audio context of the script's, and held under full scale by a limiter. The engine refuses this for sound the page may not read (another site's without its leave, protected media): then the tab ends at 100 % and its card says why. The element is turned down only once the louder sound is seen to arrive, and has its own again when that stops, so a page is not silent for it.
- What a page plays through Web Audio goes through a gain in front of the end of its graph.
- What was there before the script has to be found once, and no step of that holds the page up for more than some milliseconds. DevTools names every media element that has a player (`Media.enable`), also one that is nowhere in the page, and says how many Web Audio contexts there are. Their nodes it does not name: the script goes through what the page can reach from its names, elements and listeners, 4 ms at a time, and DevTools reads the variables of functions and the private members of objects for it (`volume_step` in `wvshim.cpp`, `seek` in the script). The engine's own search through the whole heap (`Runtime.queryObjects`) takes 13 ms for each MB, all in one stop, so it is used only for a page with less than 3.5 MB.
- A sound that no name leads to is not found. When the engine says the page is heard while all the script knows of has been silent for 2.6 seconds, the tab goes back to 100 %, and its card offers a reload with the volume asked for. At 0 % the engine mutes the page as well, so that is silence for every page.
- The host and the script speak through a DOM event whose name is a random token of the view.

A volume belongs to the tab and to the site it was set on (`src/tabs/tab_volume.iyi`): another site is at 100 %, or at what `src/store/site_volumes.iyi` keeps for it. Views of agents refuse a volume.

## Hidden parts of pages

"Hide this part" has one script (`native/wvshim/hide_script.h`) and three places that know nothing of how it works: the store (`src/store/hidden_parts.iyi`), the bar (`src/frame/hide_bar.iyi`) and the list (`src/frame/hidden_list.iyi`).

- **A part is known by signs, not by a selector.** Its id, the names a person wrote (what a build tool made is cut out), elements and attributes of the site's own, its title or first words, what is built into it, the landmark it is in. Each sign weighs less the more of the page has it. A thing is the part when it has about half of the weight and clearly more than anything else on the page had when the rule was made; one with another title is not. A paid entry of a list means all paid entries, any other entry only itself. In doubt nothing is hidden.
- **Before anything is drawn.** The shim has the rules by site (`wv_hide_rules`), in a book for the normal windows and one for each private window. As a navigation to a site with rules starts, it gives the engine the script for the next document (DevTools' `Page.addScriptToEvaluateOnNewDocument`, in an isolated world), before the engine goes on. The script looks at what the parser and the page add in a `MutationObserver`, which runs before the next frame, and sets `display: none !important` on the part. A box that comes in pieces and looks like the part so far is held back until it is whole. A page of a site without rules gets no script.
- **The page** can see that style and nothing else: no name, sheet, attribute or listener of goodnet's. It is what it would see if a script of its own had hidden the box, so frameworks get along with it. A page that takes it off again at once wins after some rounds, as it would hang otherwise.
- **What must stay**: the main part, the only heading, most of the text or of what is in view. It is judged when the part is chosen and again on each page. What lies over the page may be large; with a dialog go the sheet behind it and the lock that keeps the page from scrolling (`overflow`, a fixed body, `inert`, and the engine's own modal state, which would leave the page dead).
- **Choosing.** Less and More step through boxes that look different. The edge and a sheet that takes the mouse are windows of goodnet's own over the page (`src/app/page_cover.iyi`), so the page hears of no press. The script tells where the part is as the page scrolls.
- **Agents** have none of it in their own tabs. In a shared tab they read what the user sees, as goodnet's tools leave out what is not displayed; they are not told that something is hidden.

## What is new on a page

"Tell me what is new here" has one script (`native/wvshim/news_script.h`), a store that does not know what the script keeps (`src/store/page_news.iyi`), the words (`src/tabs/tab_news.iyi`), and what is seen of it (`src/frame/news_card.iyi`).

- **A mark** is what is left of one text of the page, a paragraph, a cell, the title of an entry: 17 letters made with a number of this page's own, of which one part is a hash of the text, one a hash with all numbers alike, one says which place it stands in by the names around it, and five letters are shared by texts that are alike. The text cannot be had from them. At most 700 whole marks and 4000 short ones a page, 1 to 3 KB for most.
- **New** is what is not among the marks, wherever it stands, so what only moved is not. One that stands where a mark is gone is a changed one when it is like it. A difference in numbers alone counts for prices, versions, hours and in sentences.
- **Noise** is kept as well: a place that has something else on each visit, or changes by itself while the page is open, is told no more. A text in the place of another that it is not like counts only when that place has been seen to keep its text for a visit, or others like it stand as they were; without that, the saying of the day would be news on the first day back. A table's column in which every number is another is one of readings. In doubt nothing is told.
- **A visit** goes on while the user is back within half an hour. What was in view for two seconds is known by the next one, if the user was there for fifteen seconds in all; the rest stays new, for three visits at most.
- **The page** gets the script after it has loaded, in an isolated world, and only if its address is marked (`news_key`: the pages of a thread are one, and what says how a page is shown does not count). The script changes nothing in it, and the lines are a window of goodnet's own over the page (`src/app/page_cover.iyi`). Each page in view has a desk with its lines and its card; the keys go to the card of the page in use.
- **Private windows** have no store, so nothing is offered or looked up there. The shim refuses views of agents, and an agent in a shared tab is not told that a page is marked.

## Motion

Motion has three levels: Full, Reduced and Off. By default it follows Windows' animation setting. Reduced keeps only short fades. Off makes every change instant. Changes are built from kilim's clock and tweens, and the frame timer runs only while a tween is live.

## What a page can tell

A page should not see which browser made of WebView2 it is in. goodnet's scripts in a page take the functions they need before a script of the page runs, and put no name into its window. The last of them takes `chrome.webview` away from every web page, which Edge does not have (`key_script` in `native/wvshim/wvshim.cpp`). What stands in front of a function of the page's is a `Proxy` of it, so its text is the engine's. `tests/app/plain_window_test.iyi` looks at a page, its frames and a window it opens as a curious page would. What is left, and why:

- **WebView2 names itself.** `navigator.userAgentData.brands` and the `Sec-CH-UA` header have "Microsoft Edge WebView2" beside "Microsoft Edge". A window that a page opens has `EmbeddedBrowserWebView` until its view is ready. That is the engine's, and true of every program with it.
- **The `goodnet:` scheme.** The engine knows it as an address with a host, so `new URL('goodnet://settings').origin` is not `null` as for a scheme it does not know. goodnet's own pages are told apart by that origin.
- **Functions without their name.** A `Proxy` reads `function () { [native code] }`, where the engine's own has its name. These are the calls that ask for a camera, a screen, a device, a connection, a picture-in-picture window or a file, and `click()`: goodnet has no other way to know that a page uses them, and would unload or miss it. In a tab whose volume was changed there are also `volume`, `play`, `attachShadow` and Web Audio's `connect` and `disconnect`.
- **Its icon is asked for again** in its full size, through the page's own network, so `performance.getEntriesByType('resource')` has it (see Site icons).
- **A tab an AI agent acts in** has file pickers that answer as if the user had closed them, and a line on the console that says so.
- **The Chrome Web Store** has goodnet's button on it (`native/wvshim/store_button.h`), and no other site.

## Build outputs

| Output | Made by |
|---|---|
| `build\goodnet.exe`, `build\wvshim.dll` | `build.ps1 -Release` |
| `build\test\` | `build.ps1 -Test`, a separate build with test seams that the normal build does not include |
| `build\goodnet-setup-<version>.exe` and its `.sha256` file | `build.ps1 -Package`, which runs Inno Setup on `installer\goodnet.iss` |

The `build\` folder is ignored by git.
