# Changelog

What changed in each version of goodnet, for people who use it.

## 0.1.3

- A new tab has the cursor in the address box, as in other browsers ([#2](https://github.com/deAYS/goodnet/issues/2)).
- To begin in the search box of the page instead, change "Cursor on a new tab" in Settings, Start.
- Ctrl+S in a PDF folds the tabs and no longer opens a "Save as" window.

## 0.1.2

- With Mica or Acrylic turned on, goodnet no longer closes at the start on some versions of Windows.
- Where Windows cannot make the window see-through, the window stays solid.
- What you hid with "Hide this part" no longer shows for a moment in a new tab or a peek on a slow PC.
- Ctrl+S, Ctrl+K and F1 are not lost when you press them just as a page opens.
- The window stays smooth while a page loads on a slow PC.

## 0.1.1

- goodnet no longer closes at the start on some PCs ([#1](https://github.com/deAYS/goodnet/issues/1), found by [@Tuntii](https://github.com/Tuntii)).
- goodnet can be your default browser. If you pressed "Make goodnet the default browser" in 0.1.0, press it once more.
- goodnet also starts when the PC's clock was set back by weeks, or when an old graphics driver refuses to draw.
- A page that opens its popup far off the screen no longer closes goodnet on a scaled display.
- Agent access works when a folder's name has a rare letter or an emoji.

## 0.1.0 preview

The first public version. It is an early preview: expect rough edges, and see the [limits](README.md#limits-in-this-preview).

### Tabs and windows

- Standard, Compact and Vertical layouts, and four tab styles: Soft, Float, Pill and Quiet.
- Ctrl+S folds the tabs to their icons and opens them again, in every layout.
- Two pages side by side in one tab, with a divider to drag.
- Pinned tabs, drag to reorder, tabs that become windows, and closed tabs and windows that reopen.
- "Close tabs opened from this one", with Undo.
- A mark on a tab that loads, plays sound, or uses the camera or the microphone. The tab's menu can stop each.
- A volume for each tab, from 0 to 300 %. "Mute other tabs" silences the rest.
- Tabs you do not use are unloaded to free memory. They come back where you were on the page.
- Windows and tabs come back after a crash, an update or a restart.
- Private windows with a page engine of their own. Their data is deleted when the last one closes.
- Full screen, and picture in picture for video.

### Finding things

- One address box for addresses and searches, with suggestions from your open tabs, bookmarks and history.
- A choice of search engine, and engines of your own with a keyword.
- Ctrl+K for tabs, bookmarks, history, settings and commands. It also answers sums and changes of unit.
- Ctrl+F on the page, and Ctrl+Shift+F in all open tabs at once.
- Rewind shows which tabs were open, up to six days back, and brings them back.
- Bookmarks with folders, tags and short names, and history with search.
- Downloads with warnings for files that can run programs.
- F1 shows every shortcut. A practice page with eight short lessons teaches the most useful ones.

### Looks

- Six colour themes, each dark and light, and any accent colour.
- Mica and Acrylic on Windows 11, off at first.
- A short opening with the globe. Any key or click ends it, and a setting turns it off.
- Three levels of motion: Full, Reduced and Off. It follows Windows until you choose.
- A new tab with a search box, shortcuts in folders, a turning globe, six wallpapers or your own pictures.
- Tab corners, tab width, density, the toolbar's buttons, the text size and the font are yours to choose.

### On the page

- goodnet's own menu on a right click.
- Cards for a page's questions, and for permissions such as the camera. Your answer to a permission is remembered for each site.
- "Copy clean link" leaves out trackers.
- Peek: Shift and a click shows a link's page on a card over the one you read.
- "Hide this part" takes a box off a site for good. The address box can bring it back.
- "Tell me what is new here" marks a page, and shows what is new or changed the next time you come.
- "Show QR code" opens the page on a phone. The code is made on your PC.
- A card says why an address did not load, and tries again when the network is back.

### Privacy

- No account and no telemetry. The [README](README.md#privacy) lists all that leaves the PC.
- "Save passwords" and "Fill in forms" by the page engine, each with a switch, and never in private windows.
- goodnet can remember which user name or mail address you use on a site, never the password.
- "Guests are watching" (F9) hides the names of your other tabs, your history and your suggestions.
- Passwords, codes and tokens in the address of a page are left out of history, sessions, Rewind and suggestions.
- "Clear browsing data" by time range.

### Extensions

- Extensions from the Chrome Web Store. Each package is checked, and its permissions are shown first.
- Toolbar buttons, popups and pins. An update that wants more permissions asks first.

### Moving in

- Import of bookmarks and history from Chrome, Edge, Dia and Firefox. Passwords and cookies are never read.
- A first page with theme, layout, import and default browser.
- An installer for your own account, without administrator rights.
- Updates come from GitHub, are checked against a signature, and are installed when goodnet restarts.

### Screen readers and keys

- The window, its menus and its cards have names for screen readers.
- Everything in the window can be reached with the keyboard. F6 goes from part to part.

### AI agents

- An AI program can use goodnet over the Model Context Protocol. This is off at first, and each connection asks you.
- An agent has tabs of its own, and sees another tab only when you share it.
- An agent cannot type into password or payment fields, and is told no password.
- An agent needs your yes before it sends a form with a password or payment fields.
