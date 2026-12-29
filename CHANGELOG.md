# Changelog

What changed in each version of goodnet, for people who use it.

## Unreleased

- A new tab can start with the keyboard in the address box: turn on "Start in the address box" under Settings, Start, New tab ([#2](https://github.com/deAYS/goodnet/issues/2), asked for by [@sdogruyol](https://github.com/sdogruyol)).

## 0.1.2

- With Mica or Acrylic turned on, goodnet no longer closes at the start on some versions of Windows. Where Windows has no see-through window to give, the window stays solid.
- What you hid on a site ("Hide this part") is not seen for a moment any more when the site opens in a new tab or a peek on a slow PC.
- Ctrl+S, Ctrl+K and F1 are not lost when you press them just as a page opens.
- The window stays smooth while a page loads on a slow PC: goodnet waited for a picture of the page to colour its toolbar.

## 0.1.1

- goodnet no longer closes at the start on some PCs. It ended when Windows gave its icon a high number, which happens more often the longer a PC has been on ([#1](https://github.com/deAYS/goodnet/issues/1), found by [@Tuntii](https://github.com/Tuntii)).
- goodnet can be your default browser. In 0.1.0 Windows did not offer it, as goodnet had told Windows a wrong place. If you pressed "Make goodnet the default browser" there, press it once more.
- It also starts when the PC's clock was set back by weeks, and when an old graphics driver refuses to draw: Windows' own software drawing takes over then.
- A page that opens its popup far off the screen no longer ends goodnet on a scaled display.
- Agent access works when a folder's name has a rare letter or an emoji.

## 0.1.0 preview

The first public version. It is an early preview: expect rough edges, and see the [limits](README.md#limits-in-this-preview).

### Tabs and windows

- Standard, Compact and Vertical layouts, and four tab styles: Soft, Float, Pill and Quiet.
- Ctrl+S folds the tabs to their icons and opens them again, in every layout.
- Two pages side by side in one tab, with a divider to drag. The two are pinned, moved, closed, reopened and restored as one.
- Pinned tabs, drag to reorder, tear off into a window, reopen closed tabs and windows, "Close tabs opened from this one" with Undo.
- A mark on a tab that loads, plays sound, or uses the camera or the microphone, and a way to stop each from the tab's menu.
- A volume for each tab, from 0 to 300 %, with the wheel over its speaker. "Keep for" a site remembers it. "Mute other tabs" silences the rest.
- Tabs you do not use are unloaded to give memory back, after a time you choose or when the PC runs short. They come back where you were on the page. "Unload tab" does it at once and says how much it freed.
- Windows and tabs come back after a crash, an update or a restart.
- Private windows with a page engine of their own, whose data is deleted when the last one closes.
- Full screen, and picture in picture for video.

### Finding things

- One address box for addresses and searches, with suggestions from your open tabs, bookmarks and history. A choice of search engine, and engines of your own with a keyword.
- Ctrl+K for tabs, bookmarks, history, settings and commands. It also answers sums and changes of unit.
- Ctrl+F on the page, and Ctrl+Shift+F in all open tabs at once.
- Rewind: drag a line back through the day, up to six days, see which tabs were open, and bring them back.
- Bookmarks with folders, tags and short names; history with search; downloads with warnings for files that can run programs.
- F1 shows every shortcut. A practice page with eight short lessons teaches the most useful ones.

### Looks

- Six colour themes, each dark and light, and any accent colour.
- Mica and Acrylic on Windows 11, off at first.
- A short opening: the globe rises, smiles and flies to its place. Any key or click ends it, and a setting turns it off.
- Three levels of motion: Full, Reduced and Off. Windows' own setting decides until you choose.
- A new tab with a search box, shortcuts in folders, a turning globe, six wallpapers or your own pictures.
- Tab corners, tab width, density, the toolbar's buttons, the text size and the font are yours to choose.

### On the page

- goodnet's own menu on a right click, cards for a page's questions, and cards for camera, microphone, location and other permissions, remembered for each site.
- "Copy clean link" leaves out what only follows people from site to site.
- Peek: Shift and a click shows a link's page on a card over the one you read. Esc closes it, "Keep as tab" keeps it.
- "Hide this part" takes a box off a site for good. The address box says how many are hidden and brings them back.
- "What is new here?" marks a page, and shows what is new or changed the next time you come.
- "Show QR code" opens the page on a phone. It is made on your PC.
- An address that did not load gets a card that says what happened and tries again when the network is back.

### Privacy

- No account and no telemetry. The [README](README.md#privacy) lists all that leaves the PC.
- "Save passwords" and "Fill in forms" by the page engine, each with a switch, and never in private windows.
- goodnet can remember which user name or mail address you use on a site, never the password.
- "Guests are watching", F9: the names of your other tabs, your history and your suggestions stay out of sight while somebody looks at your screen.
- Passwords, codes and tokens in the address of a page are left out of history, sessions, Rewind and suggestions.
- "Clear browsing data" by time range.

### Extensions

- Extensions from the Chrome Web Store: each package is checked before it is unpacked, and its permissions are shown first.
- Toolbar buttons, popups and pins. An update that wants more permissions asks before it is installed.

### Moving in

- Import of bookmarks and history from Chrome, Edge, Dia and Firefox, with the counts shown before anything is written. Passwords and cookies are never read.
- A first page with theme, layout, import and default browser.
- An installer for your own account, without administrator rights. Updates come from GitHub, are checked against a signature, and are installed when goodnet restarts.

### Screen readers and keys

- The frame, its menus and its cards have names for screen readers, through Windows' UI Automation.
- Everything in the frame can be reached with the keyboard; F6 goes from part to part.

### AI agents

- Off at first: an AI program can use goodnet over the Model Context Protocol. Each connection asks you, an agent has tabs of its own, and it sees another tab only when you share it.
- An agent cannot type into password or payment fields, is told no password, and needs your yes before it sends a form that has one.
