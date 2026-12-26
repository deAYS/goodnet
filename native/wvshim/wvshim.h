/* wvshim: a C API over Microsoft WebView2 for goodnet.
 *
 * Strings are UTF-16 and null-terminated. Every function must be called on the
 * thread that called wv_env_create, which must run a message loop: callbacks
 * arrive from that loop, never from inside a wv_ call. int32_t results are
 * HRESULTs. */
#ifndef WVSHIM_H
#define WVSHIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef WVSHIM_BUILD
#define WV_API __declspec(dllexport)
#else
#define WV_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct wv_env wv_env;
typedef struct wv_view wv_view;

/* SOURCE: text = new URL (empty for a data: URL, as WebView2 reports it); value 1 = the
 *   change stays in the same document (pushState, replaceState, a fragment, a step over
 *   such entries), 0 = a new document.
 * TITLE: text = document title.
 * NAV_START: a navigation of the page (its main frame) starts; value = its id, the
 *   low 30 bits of WebView2's navigation id. A redirect starts it again, same id.
 *   Ids only increase, so the host takes the highest it has seen as the latest. text = one
 *   letter for the kind (n new document, b back or forward, r reload; n when the engine
 *   does not say), then p when the request carries a Content-Type (a form sent by POST),
 *   u when a user gesture started it, d when it is a redirect, a space and the address
 *   asked for (at most 8192 units).
 * NAV_DONE: value bit 0 = 1 success / 0 failure, bits 1 to 30 = the navigation's id
 *   as for NAV_START, text = the HTTP status (0 when the engine does not say; without one a
 *   failure gives its COREWEBVIEW2_WEB_ERROR_STATUS as a number below 0), a space
 *   and the URL as for SOURCE. The download the last started navigation became ends it with
 *   success and the page's URL, which the download did not change; any other download ends
 *   none. NAV_START, COMMIT and NAV_DONE arrive in the order WebView2 raised them.
 * COMMIT: a navigation of the page committed a new document (WebView2's
 *   ContentLoading; an error page too, a same-document navigation not); value = its id
 *   as for NAV_START, negative when the document is the browser's own error page, text =
 *   the page's URL as for SOURCE.
 * HISTORY: value bit 1 = can go back, bit 2 = can go forward.
 * FOCUS: value 1 = the page got the keyboard focus, 0 = it lost it.
 * ACCELERATOR: value = the command of the accelerator pressed (see
 *   wv_view_set_accelerators).
 * TAB_OUT: Tab or Shift+Tab would leave the page; value 1 = forward (past its last
 *   element), 0 = backward (before its first). The page keeps the focus until the
 *   host moves it.
 * ZOOM: the page's zoom factor changed (Ctrl+wheel, or wv_view_set_zoom); value = the
 *   new factor in thousandths (1000 is 100 %).
 * NEW_WINDOW: the page asks for a new window (window.open, a link or form with a
 *   target); value = the request's id (> 0), text = the URL. The request is held until
 *   the host answers it with wv_new_window_open or wv_new_window_block; the page waits
 *   meanwhile. Closing the view, or a navigation of its page starting (before that
 *   NAV_START), or its new document committing, blocks what is left; a request raised
 *   while a navigation is starting is blocked at once and never reported.
 * CLOSE_REQUESTED: the page called window.close().
 * SCRIPT: the result of wv_view_execute_script; value = its id, text = the result as
 *   JSON, empty when the script failed.
 * CERT_ERROR: WebView2 could not verify a server's certificate while loading the page or
 *   one of its resources (ServerCertificateErrorDetected, after the failed NAV_DONE of a
 *   navigation); text = the request's URL. WebView2 handles the error as it does without
 *   a handler.
 * DIALOG: the page raised a script dialog (alert, confirm, prompt, or the leave check
 *   of beforeunload); value = the request's id (> 0), text = its message, cut to 2000
 *   units. The page waits until wv_dialog_answer. The facts of the request come from
 *   wv_dialog_kind and wv_dialog_text, which fail for a request that is gone: a
 *   navigation of the page starting (before that NAV_START) cancels what is left, as
 *   does closing the view; a dialog raised while a navigation is starting is cancelled
 *   at once and never reported. The browser's own dialogs are off.
 * LEAVE: the answer to wv_view_ask_leave; value 1 = the page let go (its probe navigation
 *   started, whether it asked its visitor or not; the shim cancelled it, the page is as it was,
 *   and no NAV_START or NAV_DONE is sent for it), 0 = the visitor chose to stay.
 * DIALOG_GONE: the held dialog with this id (value) was cancelled by the shim because the frame
 *   that raised it started a navigation (or ended): the host forgets it without answering.
 *   Dialogs of frames that ended are never completed while the view lives (the browser
 *   process would end); closing the view answers them.
 * PROCESS_FAILED: value 0 = the browser process exited (every call on the view fails from
 *   here, except wv_view_close; wv_env_on_exit reports it later), 1 = the page's process
 *   exited (the view lives, shows the browser's own error page and answers wv_view_reload;
 *   its held requests and dialogs were answered as a cancel), 2 = the page is unresponsive,
 *   3 = another process failed (a frame's, say). The leave check and the held requests and
 *   dialogs of a view that got 0 or 1 are gone, and no LEAVE follows.
 * FAVICON: the page's icon changed (it can fire often; the host decides when to ask for
 *   the image, wv_view_request_favicon).
 * FAVICON_READY: the answer to the latest wv_view_request_favicon (an older one still
 *   waiting is dropped, as is one for a view being closed); value n > 0: the page's icon
 *   is ready as n x n pixels for wv_view_favicon_pixels; 0: the page has no icon; -1: its
 *   icon cannot be used (larger than 256 x 256 or 1 MB, not an image, or the request
 *   failed) and the host keeps what it has.
 * AUDIO: the page started (value 1) or stopped (0) playing sound.
 * BUSY: what the page of the view is seen to use, as bits: 1 HID, 2 USB, 4 serial, 8
 *   Bluetooth, 16 a camera, a microphone or the screen in use, 32 a WebRTC connection up, 64 text
 *   edited by the user, 128 a download going on (in progress, or interrupted and able to
 *   resume), 256 a picture in picture window open, 512 text edited in a frame of the page, 1024 files
 *   given to the page by the user (told again for each), 2048 a camera and 4096 a microphone that
 *   records now (16 is there while the page only asks, too). The value is the full set; a new
 *   document starts it again from the downloads. Reports come from a script of the page's
 *   frames with the view's secret; the engine does not say.
 * DEVTOOLS_DONE: the call wv_devtools_call made with this id (value) is over: its answer, or
 *   the failure or timeout, waits for wv_devtools_take.
 * DEVTOOLS_EVENT: an event a wv_devtools_subscribe asked for; value = a negative id, text =
 *   "<event name> <session id>" (the session id is empty for the page itself), the event's
 *   parameters wait for wv_devtools_take.
 * DEVTOOLS_IDLE: DevTools was idle for the set time and was released (frame sessions detached,
 *   domains turned off); the host enables again what it needs before its next call.
 * DEVTOOLS_SESSIONS: the sessions of cross-site frames changed; value = how many there are
 *   (wv_devtools_sessions lists them).
 * NAV_REFUSED: a navigation of an agent's page (value = its id, 0 for a frame's) went to an
 *   address its rules refuse (wv_view_set_agent_rules) and was cancelled; text = the URL. A
 *   refused navigation the host never heard of sends no NAV_START or NAV_DONE.
 * HIST_LIST: the answer to wv_history_read(id): value = the id, text = the engine's current
 *   index, then one address per line, oldest first; "" when the engine could not say.
 * KEY_PRESS: Ctrl+K, Ctrl+S or F1 alone was pressed (not repeated) while the page had the focus
 *   and the shim let it through to the page; value = press id << 1 | 1 when the view has a
 *   document, 0 in the low bit while a navigation is open; WV_KEY_F1 or WV_KEY_S is added. The
 *   page's script answers with one letter.
 * KEY_VERDICT: that answer, once per press and only while it is awaited; value = press id
 *   << 8 | the letter: 'U' the page did not use the key, 'H' it prevented it, 'S' it stopped
 *   it. Later letters, other messages and more than 20 in a second are dropped.
 * CONTENT_MESSAGE: a message a goodnet:// page sent once its page has committed: value 1 from
 *   its main document, 0 from a frame of it; text = the document's address, a line feed, the
 *   navigation's token, a line feed, the message. Messages from web pages are never sent.
 * RELEASED: the last event for that events_user; the view is gone. */
/* The bits of a KEY_PRESS value that say the key was F1 or Ctrl+S; neither: Ctrl+K. */
enum { WV_KEY_F1 = 0x1000000, WV_KEY_S = 0x2000000 };

enum {
    WV_EVENT_SOURCE = 1, WV_EVENT_TITLE = 2, WV_EVENT_NAV_DONE = 3, WV_EVENT_HISTORY = 4,
    WV_EVENT_FOCUS = 5, WV_EVENT_ACCELERATOR = 6, WV_EVENT_TAB_OUT = 7, WV_EVENT_ZOOM = 8,
    WV_EVENT_NAV_START = 9, WV_EVENT_COMMIT = 10, WV_EVENT_NEW_WINDOW = 11,
    WV_EVENT_CLOSE_REQUESTED = 12, WV_EVENT_SCRIPT = 13, WV_EVENT_CERT_ERROR = 14,
    WV_EVENT_DIALOG = 15, WV_EVENT_LEAVE = 16, WV_EVENT_PROCESS_FAILED = 17,
    WV_EVENT_DIALOG_GONE = 18, WV_EVENT_FAVICON = 19, WV_EVENT_FAVICON_READY = 20,
    WV_EVENT_AUDIO = 21, WV_EVENT_BUSY = 22, WV_EVENT_DEVTOOLS_DONE = 23,
    WV_EVENT_DEVTOOLS_EVENT = 24, WV_EVENT_DEVTOOLS_IDLE = 25, WV_EVENT_NAV_REFUSED = 26,
    WV_EVENT_DEVTOOLS_SESSIONS = 27, WV_EVENT_HIST_LIST = 28, WV_EVENT_KEY_PRESS = 29,
    WV_EVENT_KEY_VERDICT = 30, WV_EVENT_CONTENT_MESSAGE = 31,
    /* A page asks for a permission the host answers: value is the request id, text the origin
     * the request came from. The page waits until wv_permission_answer. */
    WV_EVENT_PERMISSION = 32,
    /* A page asks for its context menu (a right click, the menu key or Shift+F10): value is the request id,
     * text a JSON object: kind (the target, COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND), x and y (the location in
     * physical pixels from the view's corner), keyboard, editable, page and frame (their addresses), link,
     * link_text, source and selection (each a string, or null when there is none), and items:
     * WebView2's default items, each with name (WebView2's name for it), label, shortcut, id (the command
     * id), enabled, checked, kind (COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND) and children (two levels at most).
     * The page waits until wv_context_menu_answer. */
    WV_EVENT_CONTEXT_MENU = 33,
    /* The answer to the latest wv_view_load_icon: value n > 0: the icon is ready as n x n pixels for
     * wv_view_site_icon_pixels; 0 or less: it could not be loaded or is no image that can be used. */
    WV_EVENT_SITE_ICON = 34,
    /* The held permission request value was denied by the shim, as the document of the frame that
     * asked is gone. The page's own requests go at NAV_START, COMMIT and PROCESS_FAILED with no
     * such event. */
    WV_EVENT_PERMISSION_GONE = 35,
    /* Something in the page (a video, or the page itself) went full screen (1) or is no longer (0). The view fills its
     * bounds with it; the window is the host's. Not sent for one that is refused after wv_devtools_call. */
    WV_EVENT_FULL_SCREEN = 36,
    /* The user pressed the mouse, the screen or a key in the page or a frame, asked for with wv_view_tell_press. */
    WV_EVENT_OWN_PRESS = 37,
    /* The colour at the top edge of the page, 0xRRGGBB, as the page shows it now (wv_watch_top). Sent when it has
     * changed and stays, and once for each new document. */
    WV_EVENT_TOP = 38,
    /* The user pressed "Back to tab" in the engine's window with the picture in picture of a video of the page (or of a
     * frame): the picture is gone, the video goes on as it was, and the user wants to see the tab. Not sent for the
     * window's other buttons, nor when the page ends its picture itself. */
    WV_EVENT_PICTURE_BACK = 41,
    /* A Chrome Web Store page's own button asked the engine to add an extension, a moment after a click of the user's in the
     * page: text is its ID, as the page gave it. The engine's download of it, which cannot succeed, was cancelled. */
    WV_EVENT_STORE_ADD = 40,
    /* goodnet's own button on a Chrome Web Store page (wv_store_watch): value is a WV_STORE_*, text the ID of the item the
     * page shows. */
    WV_EVENT_STORE_BUTTON = 42,
    /* Ctrl went down in the page, with nothing else held: a shortcut may follow. */
    WV_EVENT_CTRL_DOWN = 43,
    /* The host's own script in a page or a frame (wv_view_watch) told something: text is what follows its tag. */
    WV_EVENT_KEPT = 44,
    /* What the page answers to a volume (wv_view_set_volume, wv_view_ask_volume): value is WV_VOLUME_* bits, 0 when no document
     * of it could be asked. It can come again by itself, when more of the page's sound was found. */
    WV_EVENT_VOLUME = 46,
    /* A document told of a field for a name, or of a sign-in (wv_view_names): value is the frame's number, 0 for the page itself;
     * text is the document's address, where the mouse is in the view (x and y in pixels, a line each) and the word, as
     * names_script.h has it. */
    WV_EVENT_NAMES = 58,
    /* A key that the list of names has (wv_view_names_list) went down: value is its virtual key. The page does not see it. */
    WV_EVENT_NAMES_KEY = 59,
    /* The script of the hidden parts (wv_view_hide_call, wv_view_hide_book) told something: text is JSON (hide_script.h). */
    WV_EVENT_HIDE_TOLD = 54,
    /* The answer to a wv_view_hide_call: value is its id, text what the script answered, "" when there is no page to ask. */
    WV_EVENT_HIDE_SAID = 55,
    /* The script that tells what is new on a marked page (wv_view_news_call) told something: text is JSON (news_script.h). */
    WV_EVENT_NEWS_TOLD = 56,
    /* The answer to a wv_view_news_call: value is its id, text what the script answered, "" when there is no page to ask. */
    WV_EVENT_NEWS_SAID = 57,
    /* The page or a frame of it has begun to share the screen, a window or a tab: the user has chosen one. */
    WV_EVENT_SCREEN_SHARED = 62,
    WV_EVENT_RELEASED = 99
};

/* A new-window request. x, y (with has_position) and w, h (with has_size) are screen
 * DIPs: multiply by the scale of the opener's monitor. popup: the page gave window
 * features, which asks for a popup even without a size ('popup', 'width=500').
 * background: the request asks for a background tab: the page's last click (within a
 * second, as a script out of the page's reach reported it) was the middle button or had
 * Ctrl, without Shift; with no such click, Ctrl without Shift is held while the view's
 * window is in front. pip: the page's script said just before that it asked for a
 * picture in picture window; the request is that window. shift: the same click was the left
 * button, or Enter on a link, with Shift and without Ctrl, and no agent's. */
typedef struct wv_new_window {
    int32_t user_initiated, has_position, has_size, x, y, w, h, background, popup, pip, shift;
} wv_new_window;

/* Accelerator modifiers: exactly these are held with the key. WV_MOD_REPEAT is not a
 * key: with it the command also runs for the key's auto-repeat. */
enum { WV_MOD_CTRL = 1, WV_MOD_SHIFT = 2, WV_MOD_ALT = 4, WV_MOD_REPEAT = 8 };

typedef void (*wv_env_ready_fn)(void* user, wv_env* env, int32_t hr);
typedef void (*wv_view_ready_fn)(void* user, wv_view* view, int32_t hr);
/* kind 0 = the browser exited normally, 1 = it failed or was ended. */
typedef void (*wv_env_exit_fn)(void* user, int32_t kind);
typedef void (*wv_event_fn)(void* user, int32_t kind, int32_t value, const uint16_t* text);
/* The browser's processes and their frames, flat: per process its id, its kind (0 browser,
 * 1 renderer, 2 utility, 4 GPU), the number n of frames and n triples of frame id, parent
 * frame id (0 for a main frame) and frame kind (1 main frame, 2 iframe). count is the
 * number of values; data is valid during the call. A failed read gives count 0 and hr. */
typedef void (*wv_process_infos_fn)(void* user, const int32_t* data, int32_t count, int32_t hr);

/* S_OK, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) without a runtime, or
 * HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) when the version does not fit. */
WV_API int32_t wv_runtime_version(uint16_t* buffer, int32_t capacity);

/* What the browser of every environment made from now on is started with, besides the arguments its kind has of its
 * own; NULL or "" for nothing. Browsers that already run keep theirs. */
WV_API int32_t wv_env_arguments(const uint16_t* text);

/* On S_OK, cb runs once later with the environment (or null and the error).
 * flags: bit 0 lets the profile run browser extensions; bit 1 makes it an agent's
 * environment, whose browser is told not to count a window as covered (the flag
 * --disable-features=CalculateNativeWinOcclusion), so pages on the agent stage keep
 * painting. Bit 2 makes it a private environment: extensions are off, the engine writes no log,
 * every view is made InPrivate and a view whose InPrivate options cannot be made is not made at all,
 * and the files of the crash report folder under data_dir are deleted whenever a view's process fails. */
WV_API int32_t wv_env_create(const uint16_t* data_dir, int32_t extensions_enabled, wv_env_ready_fn cb, void* user);
WV_API void wv_env_release(wv_env* env);
/* Every connection of an agent's environment goes through a proxy in this process (agent_net.h). It
 * refuses this PC and its network, by the text of the address and by what a name stands for, unless
 * on is set; off again, connections to them end within a second. Off from the start. E_INVALIDARG
 * for any other environment. */
WV_API int32_t wv_env_agent_local(wv_env* env, int32_t on);
/* Reports the exit of the browser the environment runs, once: cb runs from the message
 * loop and the shim stops listening, whatever the kind (a normal exit at quit comes too).
 * Releasing the environment first cancels it. Fails when already asked for. */
WV_API int32_t wv_env_on_exit(wv_env* env, wv_env_exit_fn cb, void* user);
/* Asks for the browser's processes; cb runs once later from the message loop, never from
 * inside this call, and never after the environment is released. Fails (and cb never
 * runs) when the engine cannot list them. */
WV_API int32_t wv_env_process_infos(wv_env* env, wv_process_infos_fn cb, void* user);
/* Clears what the environment's profile made from from_ms to to_ms (ms since 1970): kinds is
 * WV_CLEAR_SITE_DATA (cookies and the storage of sites), WV_CLEAR_CACHE (cached files) and
 * WV_CLEAR_DOWNLOADS (the browser's own list of downloads, not the files), WV_CLEAR_PASSWORDS (the passwords the engine
 * saved) and WV_CLEAR_FORMS (what it kept of what was typed into forms) as bits.
 * It needs no view: the profile is kept from the first view made, and when there never was one a
 * hidden view is made to get it. cb(user, ok) runs once later from the message loop, never from
 * inside this call and never after the environment is released; ok is 1 when it worked. Fails
 * (and cb never runs) for a private or an agent environment. */
enum { WV_CLEAR_SITE_DATA = 1, WV_CLEAR_CACHE = 2, WV_CLEAR_DOWNLOADS = 4, WV_CLEAR_PASSWORDS = 8, WV_CLEAR_FORMS = 16 };
/* Whether the engine offers to save the passwords the user signs in with, and whether it keeps and offers what the user
 * types into forms (names, addresses, any text), for the environment's profile: at once for the pages there are, and for
 * every page made later. Both are off until this is called. With passwords off nothing new is saved, but the engine still
 * fills in those it has; with forms off nothing is offered. A private and an agent's environment have neither
 * (E_INVALIDARG). */
WV_API int32_t wv_env_fill(wv_env* env, int32_t passwords, int32_t forms);
/* What the view's profile has of these now: bit 0 passwords, bit 1 forms; -1 when it does not say. */
WV_API int32_t wv_view_filling(wv_view* view);
/* The browser ends with its last view, and the sign-ins that last until it ends go with it. While this is on
 * (it is off at first) the browser goes on: a hidden view, which holds next to nothing, takes the place of the
 * last one and goes when there is another. Ends with wv_env_release. E_INVALIDARG for an agent's environment. */
WV_API int32_t wv_env_stay(wv_env* env, int32_t on);
typedef void (*wv_env_clear_fn)(void* user, int32_t ok);
WV_API int32_t wv_env_clear(wv_env* env, int32_t kinds, int64_t from_ms, int64_t to_ms, wv_env_clear_fn cb, void* user);
/* The id of the view's main frame, as the process list names it; it can change with a
 * navigation, so it is read each time. */
WV_API int32_t wv_view_frame_id(wv_view* view, uint32_t* id);

/* On S_OK, cb runs once later with the view (or null and the error); events for
 * events_user start only after a view is handed out. */
WV_API int32_t wv_view_create(wv_env* env, void* parent_hwnd, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user);
WV_API int32_t wv_view_navigate(wv_view* view, const uint16_t* url);
WV_API int32_t wv_view_go_back(wv_view* view);
WV_API int32_t wv_view_go_forward(wv_view* view);
WV_API int32_t wv_view_reload(wv_view* view);
/* Asks the engine for its list of places; the answer is a HIST_LIST event with this id.
 * Answers come in the order asked. */
WV_API int32_t wv_history_read(wv_view* view, int32_t id);
/* Stops the navigation under way and the page's loading. */
WV_API int32_t wv_view_stop(wv_view* view);
/* Physical pixels, client coordinates of the parent. */
WV_API int32_t wv_view_set_bounds(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
/* The controller's bounds (client pixels of the parent: x, y, w, h) and whether it is shown (1 or 0). */
WV_API int32_t wv_view_get_bounds(wv_view* view, int32_t* out);
WV_API int32_t wv_view_parent_moved(wv_view* view);
/* The page frame: a child window of the browser window that the views of that window
 * are parented to. Its window region rounds the corners of the page (radius in pixels);
 * the region is rebuilt by wv_frame_place whenever the size or the radius changes. Its
 * background is the colour given as 0xRRGGBB. It is made visible (a view made in a hidden
 * frame stays hidden); wv_frame_show hides and shows it. Create returns null on failure. */
WV_API void* wv_frame_create(void* parent_hwnd, uint32_t rgb);
/* Added to a radius: the upper left or the upper right corner stays square, where the host's toolbar is one surface with the page. */
#define WV_SQUARE_LEFT 0x1000
#define WV_SQUARE_RIGHT 0x2000
/* Moves and sizes the frame, in the parent's client pixels, and rounds its corners. */
WV_API int32_t wv_frame_place(void* frame, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius);
/* Leaves out of the frame, for the host to draw and take the mouse on: left and top pixels of its edges, and a hole of
 * w x h pixels at x, y with rounded corners (0 for none of each). It stays until the next call. */
WV_API int32_t wv_frame_cut(void* frame, int32_t left, int32_t top, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius);
/* The page on the move (page_move.cpp). wv_move_begin takes a picture of the page frame as it looks, lays it and the live
 * page over the window where they are (places: x, y, w, h and the corners' radius as for wv_frame_place now, then at the end, in the parent's client
 * pixels; ring_rgb the edge of a card, which one without round corners has not, its width in pixels in the upper byte, 0 for 1) and hides the frame itself: the host then gives the frame and its view their last place and size at once.
 * wv_move_go moves the whole, corners and edge included, to its end (there 1) or back (0) from where it is, on Windows' own
 * frames; it turns there wait_ms from now, as what the host's window draws now is seen that much later. wv_move_still fades the old picture out (shown 0) once the page has drawn its new size, or in again. wv_move_land
 * shows the frame itself again, under the moved picture; wv_move_free, some frames later, takes the picture away. Null, and
 * why in hr, when it cannot be done: the host then places the page at once. dxgi_device is the host's drawing device.
 * cap is null, or a toolbar in one colour with the top of the page, so that no edge and no round corner stands between the two
 * on the way: its 0xRRGGBB, where it begins and ends along the card's top now and at the end, how far above the card its ground
 * ends, the radius of the curve that joins it to the card's left side (0 for none) and where that curve is cut on the left.
 * wv_move_tint gives it another colour on the way. */
typedef struct wv_move wv_move;
/* Takes the picture of the page for a move that may come soon, on a thread of its own, and looks through it: wv_move_begin with the
 * same frame and places finds it ready, for half a second, and has then little left to do. Null for places drops what there is of the frame. */
WV_API void wv_move_ready(void* top, void* frame, const int32_t* places);
WV_API wv_move* wv_move_begin(void* top, void* frame, void* dxgi_device, const int32_t* places, uint32_t ring_rgb, const int32_t* cap, int32_t* hr);
WV_API int32_t wv_move_tint(wv_move* move, uint32_t rgb);
/* at: the time it is said at (wv_move_clock), 0 for now. Two pages that go at once are told the same. */
WV_API int32_t wv_move_go(wv_move* move, int32_t there, int32_t ms, double wait_ms, double at);
WV_API double wv_move_clock(void);
WV_API int32_t wv_move_still(wv_move* move, int32_t shown, int32_t ms);
/* A page whose edge is pulled by the mouse: a move begun with one place for both ends stands at `place` from now on, x, y, w, h and the radius, while its
 * frame, which nobody sees, may be wider (wide): the page is cut off at its right edge, and its scrollbar stays there. Seen with wv_move_show, which
 * shows all that was said of the moves in the window at once. */
WV_API int32_t wv_move_pull(wv_move* move, const int32_t* place, int32_t wide);
WV_API int32_t wv_move_show(wv_move* move);
/* The live page has the layout of its place at the end (1, from the start) or the one of the old picture (0): said with
 * each size the host gives the view on the way. */
WV_API int32_t wv_move_laid(wv_move* move, int32_t there);
/* The page has a video at `now` (x, y, w, h in the page's pixels), which plays on over the old picture and goes with the move
 * to `end`, its place in the last layout; without one (null) that is guessed. An error for one that a smaller page would cut off: the old picture has it. wv_move_video_seen says where the
 * live page has the video, each time that changes (null: nowhere any more), wv_move_video_end that it ends elsewhere than was said: it
 * goes there in ms. */
WV_API int32_t wv_move_video(wv_move* move, const int32_t* now, const int32_t* end);
/* The page is about to be drawn anew, with the video elsewhere: a copy of it as it is now stands in its place until wv_move_video_seen says
 * where it is then. Taking the copy lasts about as long as wv_move_print_ms says (the picture of the page did), in which the page must stay
 * as it is. The page does so until then (its clock, Date.now()): when the copy is not there by that time, the video of the old picture is taken for it. */
WV_API int32_t wv_move_video_hold(wv_move* move, double until);
WV_API int32_t wv_move_print_ms(wv_move* move);
WV_API int32_t wv_move_video_seen(wv_move* move, const int32_t* now);
WV_API int32_t wv_move_video_end(wv_move* move, const int32_t* end, int32_t ms);
WV_API int32_t wv_move_land(wv_move* move);
WV_API void wv_move_free(wv_move* move);
/* A mouse message that came to the host's window, as the page's own was hidden for a move: the page is shown again and its window at that place gets it.
 * 0 when there is none. */
WV_API int32_t wv_frame_mouse(void* frame, uint32_t msg, uint64_t wp, int64_t lp);
WV_API void wv_frame_set_color(void* frame, uint32_t rgb);
WV_API void wv_frame_show(void* frame, int32_t visible);
/* What the frame shows now, 0xAARRGGBB, rows from the top; see-through outside its shape. Without out only the size. */
WV_API int32_t wv_frame_pixels(void* frame, uint32_t* out, int32_t capacity, int32_t* width, int32_t* height);

/* 1 when nobody can see the window: other windows that nothing shows through cover all of it that is on a display, or it
 * is on another virtual desktop. A minimized window is not looked at. */
WV_API int32_t wv_window_covered(void* hwnd);
/* Posts the message to the window whenever wv_window_covered may answer otherwise than last time; 0 ends it. */
WV_API void wv_covered_watch(void* hwnd, uint32_t message);
WV_API void wv_frame_destroy(void* frame);
/* The agent stage: a top-level window of w x h pixels far off every screen (x = y = -32000),
 * a tool window that is never activated and not in the task bar, shown without being brought
 * forward. Views of agent tabs the user is not looking at are parented to it with
 * wv_view_set_parent and stay visible to the engine, so they paint, run animation frames and
 * answer DevTools input and screenshots like a page on screen. Null on failure. */
WV_API void* wv_stage_create(int32_t w, int32_t h);
WV_API void wv_stage_destroy(void* stage);
/* Moves the view into another window (a page frame or the stage); its bounds are then in the
 * new parent's client pixels, which the host sets next. */
WV_API int32_t wv_view_set_parent(wv_view* view, void* parent_hwnd);
/* Shows (nonzero) or hides (0) the page. A hidden page reads document.visibilityState
 * "hidden" and the engine throttles it; its events still arrive. */
WV_API int32_t wv_view_set_visible(wv_view* view, int32_t visible);
/* For a page nobody looks at. Low (1): its process gives back the memory it holds in RAM; the
 * page goes on running and takes back what it touches. 0 is the usual level: the host sets it
 * before it shows the page again. */
WV_API int32_t wv_view_set_memory_low(wv_view* view, int32_t low);
/* 1 at the low level, 0 at the usual one, -1 without a view or an engine that has levels. */
WV_API int32_t wv_view_get_memory_low(wv_view* view);
/* Mutes (1) or unmutes (0) the page's sound; the view stays muted across navigations. */
WV_API int32_t wv_view_set_muted(wv_view* view, int32_t muted);
/* The volume of the page and of its frames in percent, 0 to WV_VOLUME_MOST; 100 is the page as it is. With next only the
 * documents to come have it, from their start; else the one shown too. A page at 100 gets no script and is not touched; one
 * that comes back to it has everything as it was after some seconds. Works by scripts in the page (volume_script.h) that keep it
 * from noticing. Louder than 100 is not possible for all sound: VOLUME tells. It is apart from a mute. Not for an agent's view.
 * wv_view_ask_volume only asks (VOLUME follows); S_FALSE, and nothing follows, where the page has no script. */
enum { WV_VOLUME_MOST = 300 };
enum {
    WV_VOLUME_SCRIPT = 1,    /* a document has the script */
    WV_VOLUME_PLAYS = 2,     /* something the script knows of can be heard */
    WV_VOLUME_LOUDER = 4,    /* some of that can be louder than 100 % */
    WV_VOLUME_OTHER_SITE = 8, /* some cannot: it comes from another site, which does not let the page read it */
    WV_VOLUME_PROTECTED = 16, /* some cannot: it is protected, or goes to a sound device the page chose */
    WV_VOLUME_RELOAD = 128   /* the page is heard with a sound that played before the script came and cannot be reached: it has a
                              * volume only from the start of a document. At 0 the engine mutes the page, so it never says this */
};
WV_API int32_t wv_view_set_volume(wv_view* view, int32_t percent, int32_t next);
WV_API int32_t wv_view_ask_volume(wv_view* view);
#ifdef WVSHIM_TEST
/* Test hook of the volume. Step 0: the percent the next documents' script has (100: none). 1: whether a document shown may have
 * the script. 2 and 3: the page counts as one that is heard, or as the engine says again. 5: whether the engine mutes the page. */
WV_API int32_t wv_view_test_volume(wv_view* view, int32_t step);
#endif
/* Whether the host hears of the fields for a name and of sign-ins in the page and its frames (NAMES). Off at first. S_FALSE for a
 * private or an agent's page, whose script has no such part: it is never told of anything. */
WV_API int32_t wv_view_names(wv_view* view, int32_t on);
/* goodnet's list of names is up for a field of the page (frame 0) or of a frame: 1, 2 with a row lit, 0 no more. While it is, Up, Down
 * and Escape are its keys, and with a row lit Shift+Delete (NAMES_KEY) and Enter, which the script tells of (NAMES, e). */
WV_API int32_t wv_view_names_list(wv_view* view, int32_t frame, int32_t state);
/* Says something to the script in a document: 0 the page, a frame by its number, -1 all of them. The page does not hear it. */
WV_API int32_t wv_view_names_say(wv_view* view, int32_t frame, const uint16_t* text);
/* 1 when the engine has a window of its own (its list of passwords or of what was typed) that touches this part of the view, in
 * pixels. */
WV_API int32_t wv_view_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
#ifdef WVSHIM_TEST
/* Test hook: where the mouse is in every view, in pixels from its corner; below 0 the real one counts again. */
WV_API void wv_test_names_mouse(int32_t x, int32_t y);
/* Test hook: a window that stands in for a list of the engine's, owned by the window the view is in, at a place of the view; x below
 * 0 takes it away. */
WV_API int32_t wv_test_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
#endif
/* Ends the page's use of the camera (2048) or the microphone (4096), bits of BUSY: its tracks stop, in its frames too, and
 * it hears of it as when the device goes. It may ask for them again. */
WV_API int32_t wv_view_stop_capture(wv_view* view, int32_t what);
/* 1 when the view is InPrivate (every view of an agent's environment is), 0 when not, -1 when
 * that cannot be told. */
WV_API int32_t wv_view_is_private(wv_view* view);
/* Test hook: the next private views cannot get their InPrivate options (1), or can again (0). */
WV_API void wv_test_fail_private_options(int32_t on);
/* Pages of views made from here on have a getDisplayMedia of the test's: the engine asks nothing and captures nothing, it answers
 * with the stream of an empty canvas, or with a refusal for {no: 1}. */
WV_API void wv_test_made_up_screen(void);
/* Test hook: how the environment was made, in the bits wv_env_create takes (extensions run,
 * agent, private). */
WV_API int32_t wv_test_env_flags(wv_env* env);
/* Saves the view's downloads in dir (an existing folder; null or empty restores the
 * browser's default), under the suggested name made plain and numbered when it exists,
 * with no download UI. A download whose name cannot be had is cancelled. */
WV_API int32_t wv_view_set_download_dir(wv_view* view, const uint16_t* dir);

/* Downloads. Every download of a normal or private page goes through goodnet: the browser's
 * own download window stays shut, the file goes to the downloads folder under the name the
 * browser suggests (cut to 128 units and to a path of 259), and the host is told by the handler
 * below. A download belongs to goodnet, not to the view that started it: closing the view keeps
 * it (the view is kept, empty and hidden, until its downloads end). A page of an agent's
 * environment keeps wv_view_set_download_dir's folder and is reported the same way (flag 2).
 *
 * The handler runs from the message loop with a handle (> 0, one per download of this run) and
 * the download's row, valid during the call: i64 start ms, i64 end ms (0 while it goes on), i64
 * bytes in all (0 when unknown), i64 bytes received, u8 state (0 in progress, 1 paused, 2
 * interrupted but able to resume, 3 complete, 4 cancelled, 5 failed), u8 flags (1 private, 2
 * agent, 4 the file's Mark of the Web could not be written, 8 waiting for the browser's own
 * security check, 16 the file is of a risky type and left to the browser's own window, 32 it
 * was cancelled and failed because it sat at its full size for 30 s with nothing to wait for,
 * 64 it failed because its window had no view to show in, 128 it failed because its connection ended early and
 * the engine did not start it again), then four texts each u16 units and the
 * UTF-16: the address, the page it came from (empty for a private page), the file's path and
 * the type, then an i64 naming the view the download started in (the view that opened it, when
 * that was a popup; 0 for a retry), the same number wv_view_token gives that view, then u8 why the engine stopped (its
 * COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON; 0 while it does not) and u8 more flags (1 the file is whole and Windows refused
 * it its own name, so the path is the one of its part; 2 the file the user chose to replace is in use, so it is beside that
 * one, numbered). It is called when the download starts, when its state changes and while it
 * goes on at most 4 times a second, and once more when it ends. A download that starts again
 * under a new operation after a lost connection is the same handle.
 *
 * Until it is whole a file is "name.type.crdownload" in its folder, or "name.crdownload.type" for a type the engine checks;
 * the path in the row is the one it is to have. */
typedef void (*wv_download_fn)(void* user, int32_t handle, const uint8_t* row, int32_t length);
WV_API int32_t wv_downloads_set_handler(wv_download_fn fn, void* user);
/* While wv_downloads_asking is on, each download of a page that is not an agent's waits for the
 * host to say where it is saved: fn is called from the message loop with the ask's id and the
 * suggested file name (no folder) and owner, the HWND of the window the download's view sits in (the
 * dialog opens over it; 0 for none). The download starts when wv_download_answer(id, path) is called:
 * path is the file to save to (an existing file is replaced); empty saves it where the browser
 * would; null cancels it. Each id is answered once; the browser's own window stays shut meanwhile.
 * An automatic download (not started by a click) is asked once per origin a minute; the others from
 * that origin wait for the answer and follow its folder, and are not asked. */
typedef void (*wv_ask_fn)(void* user, int32_t id, const uint16_t* name, int64_t owner);
WV_API int32_t wv_downloads_set_ask(wv_ask_fn fn, void* user);
WV_API int32_t wv_downloads_asking(int32_t on);
WV_API int32_t wv_download_answer(int32_t id, const uint16_t* path);
/* The number that names the view in a download's row (see above). */
WV_API int64_t wv_view_token(wv_view* view);
/* Where files are saved from the next view on: an existing folder; null or empty is the user's
 * Downloads folder as Windows knows it. */
WV_API int32_t wv_downloads_set_folder(const uint16_t* dir);
/* action 0 pause, 1 resume, 2 cancel; fails for a download that is over. */
WV_API int32_t wv_download_control(int32_t handle, int32_t action);
/* What is left of a download that an earlier run did not finish, by the path its row had and the time it began: 0 nothing
 * is there, 1 a part was there and is deleted, 2 the whole file was there and now has its own name, written to out. */
WV_API int32_t wv_download_settle(const uint16_t* path, int64_t start_ms, uint16_t* out, int32_t capacity);
/* Opens the browser's own window, where a file waits for its security check (flag 8), on a view
 * of the same profile that the user can see (never a hidden or parked one, nor a popup that
 * closed). With no such view it opens as soon as one is made or shown. */
WV_API int32_t wv_download_review(int32_t handle);
/* Starts an http or https address again as a download of the normal profile, in a hidden view
 * that runs no script, opens no window and answers no dialog or permission; referrer (null or
 * empty for none, http or https only) goes along as the Referer. A page that is no download
 * shows nothing. Fails for a private or agent environment and for any other address. */
WV_API int32_t wv_downloads_retry(wv_env* env, const uint16_t* url, const uint16_t* referrer);
/* Opens a file as the shell does (a double click); it returns when the opening is on its way,
 * not when the shell's Security Warning is answered. Only an existing plain file on a drive path
 * (no stream, no network path) that carries ZoneId=3 in its own mark is opened, and a file of a
 * risky type only with anyway set; otherwise it fails. */
WV_API int32_t wv_open_file(const uint16_t* path, int32_t anyway);
/* Shows a file selected in its folder; the same check of the path, without the mark. */
WV_API int32_t wv_show_in_folder(const uint16_t* path);
enum {
    WV_BIN_DONE = 0, /* it went where it was asked to */
    WV_BIN_GONE = 1, /* there is no such file any more */
    WV_BIN_NONE = 2, /* the file's drive has no Recycle Bin (or the user turned it off): nothing was done */
    WV_BIN_FAILED = 3 /* it could not be moved: another program holds it, or the folder does not allow it */
};
/* Moves a file to the Recycle Bin, with no window of the shell's and never by a final delete, and waits for it (10 s at
 * most). out: where the file is in the bin, for wv_unrecycle_file. */
WV_API int32_t wv_recycle_file(const uint16_t* path, uint16_t* out, int32_t capacity);
/* Moves a file wv_recycle_file gave the place of back to path, unless a file is there again. */
WV_API int32_t wv_unrecycle_file(const uint16_t* bin_path, const uint16_t* path);
/* Drags a file out of the window, to be copied where it is dropped; it returns when the drag is over. Nothing when the
 * mouse's button is not held (S_FALSE). */
WV_API int32_t wv_drag_file(void* hwnd, const uint16_t* path);
#ifdef WVSHIM_TEST
/* Test hook: the file the data of such a drag names (its length). */
WV_API int32_t wv_test_drag_data(const uint16_t* path, uint16_t* out, int32_t capacity);
#endif
/* 1 when a file of this name can run programs: its last extension (with no case, trailing dots
 * and spaces left out) is in the risky list. A download of such a file is left to the browser's
 * own window (flag 16); every other is handled by goodnet. */
WV_API int32_t wv_download_risky_type(const uint16_t* name);
/* The risky list itself, the one list there is, as extensions separated by spaces: its length in
 * units, or minus the room needed (with the end) when capacity is too small. */
WV_API int32_t wv_download_risky_types(uint16_t* out, int32_t capacity);
/* The colour shown where the page paints nothing, as 0xAARRGGBB; the alpha is
 * ignored (always opaque). A page with text and no background of its own gets white in place
 * of a dark colour: its text is black, as every browser paints it on white. */
WV_API int32_t wv_view_set_background(wv_view* view, uint32_t argb);
/* prefers-color-scheme for every page of the view's profile: 0 follows the
 * system, 1 light, 2 dark. */
WV_API int32_t wv_profile_set_color_scheme(wv_view* view, int32_t scheme);
/* The view's profile's preferred colour scheme (0, 1 or 2 as above), or -1 when it cannot be read. */
WV_API int32_t wv_profile_get_color_scheme(wv_view* view);
/* The permissions the view's profile keeps for origin (as the page reports it, for example
 * "https://example.com"): only the settings that are not the default. cb runs once later from the
 * message loop with count values in data, a pair per setting: its kind and its state. Kinds are
 * WebView2's COREWEBVIEW2_PERMISSION_KIND numbered from 1: 1 microphone, 2 camera, 3 geolocation,
 * 4 notifications, 5 other sensors, 6 clipboard read, 7 multiple automatic downloads, 8 file read
 * and write, 9 autoplay, 10 local fonts, 11 MIDI system exclusive messages, 12 window management,
 * 13 persistent storage. States: 1 allow, 2 deny. hr is S_OK when the list was read. */
typedef void (*wv_permissions_fn)(void* user, const int32_t* data, int32_t count, int32_t hr);
WV_API int32_t wv_view_permissions(wv_view* view, const uint16_t* origin, wv_permissions_fn cb, void* user);
/* Sets one permission of origin in the view's profile: kind as above, state 0 for the default (the
 * setting is dropped, which is what a reset is), 1 allow, 2 deny. cb(user, ok) runs once later from
 * the message loop, ok 1 when it was set. */
typedef void (*wv_permission_set_fn)(void* user, int32_t ok);
WV_API int32_t wv_view_set_permission(wv_view* view, int32_t kind, const uint16_t* origin, int32_t state, wv_permission_set_fn cb, void* user);
/* A held permission request (WV_EVENT_PERMISSION): its kind as above, or -1 when no such request is
 * held. Kinds other than downloads are held; the page waits until wv_permission_answer, which sets
 * allow (1) or deny (0) and completes the request, or E_INVALIDARG when it is not held. A navigation
 * of the view or its close answers every held request with deny, before the page goes. */
WV_API int32_t wv_permission_kind(wv_view* view, int32_t request);
/* save (1) keeps the answer in the profile; 0 (a private window's answer) asks WebView2 not to store it
 * (ICoreWebView2PermissionRequestedEventArgs3::put_SavesInProfile FALSE, where the engine has it). */
WV_API int32_t wv_permission_answer(wv_view* view, int32_t request, int32_t allow, int32_t save);
/* Answers a held context menu (WV_EVENT_CONTEXT_MENU) once: command > 0 runs the default item with that
 * command id (its id in the event's items), 0 runs nothing, and a negative command leaves the menu to
 * WebView2, which shows its own. E_INVALIDARG when it is not held (a navigation of the view, or its close,
 * answers it with nothing). */
WV_API int32_t wv_context_menu_answer(wv_view* view, int32_t request, int32_t command);
/* The words Windows' spell checker offers for a misspelled word, best first, one to a line, at most `most`: the
 * text's length in units, 0 for none (also when the word is right), or an error. Nothing is sent or written. */
WV_API int32_t wv_spelling(const uint16_t* word, int32_t most, uint16_t* out, int32_t capacity);
/* The page's zoom factor, 0.25 to 5.0 (1.0 is 100 %); ZOOM follows from the message
 * loop. */
WV_API int32_t wv_view_set_zoom(wv_view* view, double factor);
/* Shows the browser's print dialog for the page. */
WV_API int32_t wv_view_print_ui(wv_view* view);
/* The key a press stands for among the shortcuts: VK_OEM_PLUS where the keyboard's layout has no such key and this
 * one types + or =, else vk itself. mods: WV_MOD_* bits. */
WV_API int32_t wv_plus_key(int32_t vk, int32_t mods);
/* Shows the browser's find bar for the page, or takes it away (show 0). */
WV_API int32_t wv_view_find_ui(wv_view* view, int32_t show);
/* The keys the host takes while the page has the keyboard focus, replacing the
 * previous table (count 0 clears it). Each entry is vk | modifiers << 16 |
 * command << 24: a virtual-key code, WV_MOD_* bits, and a command from 1 to 127.
 * A matching key-down never reaches the page or WebView2's own shortcuts; its
 * command arrives as ACCELERATOR from the message loop, never while the key event
 * is being handled. An auto-repeat without WV_MOD_REPEAT is kept from the page too
 * but sends nothing. An entry for VK_MENU without modifiers matches Alt pressed and
 * released with no other key between, on the release. */
WV_API int32_t wv_view_set_accelerators(wv_view* view, const int32_t* keys, int32_t count);
/* Ends the page's full screen (WV_EVENT_FULL_SCREEN), whatever the page does with document.exitFullscreen. */
WV_API int32_t wv_view_leave_full_screen(wv_view* view);
/* Whether the views, those made from here on too, tell the colour at the top edge of their pages (WV_EVENT_TOP): what the
 * page's styles give, and where the screen shows something else (a picture, the light of a video) what it shows. Never
 * those of a private environment. Off at first, and the pages carry no script for it then; a page that is there when it
 * goes on tells its colour once, and follows it from its next document on. */
WV_API void wv_watch_top(int32_t on);
/* A script of the host's for the documents and frames of the views that ask for it (wv_view_watch) and of every view of an
 * agent's environment from its first document on. It runs before the page's own, and what it posts with tag in front
 * comes as WV_EVENT_KEPT. Set once, before the first view. */
WV_API void wv_watch_script(const uint16_t* script, const uint16_t* tag);
/* Puts that script into the view's next documents, or no longer. The document shown is not touched. */
WV_API int32_t wv_view_watch(wv_view* view, int32_t on);
/* The parts of pages the user has hidden (hide_script.h). A book is a list of the host's (its number is not 0) with rules by
 * site: the host of an http or https address in small letters, without "www." and port. rules is a JSON array of what the script
 * gave for a part, each with an id; NULL or "" for no rules. Pages of the site that are shown take them at once, in every view that
 * has the book; the next ones have them before they are drawn, for which wv_view_navigate waits a moment. A page of a site without
 * rules gets no script. */
WV_API int32_t wv_hide_rules(int32_t book, const uint16_t* site, const uint16_t* rules);
/* The book of the view; 0 for none, as at first. Not for an agent's view. */
WV_API int32_t wv_view_hide_book(wv_view* view, int32_t book);
/* Calls goodnetHide.<call> in the page shown, which gets the script for it when it has none yet. HIDE_SAID follows with the id. */
WV_API int32_t wv_view_hide_call(wv_view* view, int32_t id, const uint16_t* call);
#ifdef WVSHIM_TEST
/* Test hook: whether the next documents of the view get the script (step 0), whether the one shown has a world for it (1). */
WV_API int32_t wv_view_test_hide(wv_view* view, int32_t step);
/* Test hook: Windows takes this many ms longer to give a picture of the page, for the colour of its top edge; 0 as at first. */
WV_API void wv_test_top_late(int32_t ms);
/* Test hook: the engine gets the script for a site with rules this many ms later, in every view; 0 as at first. */
WV_API void wv_test_hide_late(int32_t ms);
/* Test hook: whether the document shown has the script of wv_view_news_call. */
WV_API int32_t wv_view_test_news(wv_view* view);
#endif
/* Calls goodnetNews.<call> in the page shown (news_script.h: what is new on a page the user has marked), which gets the script for it
 * when it has none yet. NEWS_SAID follows with the id. No other page gets it. Not for an agent's view or a page of goodnet. */
WV_API int32_t wv_view_news_call(wv_view* view, int32_t id, const uint16_t* call);
/* Takes that script out of the page shown. */
WV_API int32_t wv_view_news_end(wv_view* view);
/* Whether Windows has a network that leads to the internet or may do so; 1 too when it does not say. */
WV_API int32_t wv_online(void);
/* Forgets a lone Alt that is waiting for its release (the host calls it on a mouse
 * press into the page). */
WV_API int32_t wv_view_cancel_alt(wv_view* view);
#ifdef WVSHIM_TEST
/* The test seams of a view, only in the test build (build.ps1 -Test). */
/* Test hook: steps 0 Alt down, 1 focus lost, 2 focus gained, 3 Alt up, run through the
 * same code as the real events, posting nothing. Step 3 returns 1 when a lone Alt
 * would have sent its command, else 0. */
WV_API int32_t wv_view_test_alt(wv_view* view, int32_t step);
/* Test hook of Ctrl+K from a page. Step 0 runs the accelerator handling of Ctrl+K and returns
 * 1 when the shim keeps the key from the page; arg bits: 1 Alt, 2 already down (a repeat),
 * 4 Shift, 8 Win, 16 as if a navigation were open, 32 F1 or 64 Ctrl+S in place of Ctrl+K. Step 1 takes arg
 * as the letter U, H or S of the page's script, with the view's key nonce, through the same code as the page's own
 * message. Step 2 returns the microseconds from the last press to its accepted verdict.
 * Step 3 is step 1 with the click and device scripts' nonce, which is refused. Step 4 takes
 * the key script off the next documents (arg 0) or puts it back (arg 1, added at once, not
 * yet known to the engine) and returns 1 when it is on. */
WV_API int32_t wv_view_test_key(wv_view* view, int32_t step, int32_t arg);
/* Test hook: the keyboard's layout as wv_plus_key hears of it: whether it has a key of its own for + (-1: Windows'
 * own answers again), and what types + and =, each vk | 1 << 8 for one that takes Shift. */
WV_API void wv_test_layout(int32_t plus, int32_t plus_types, int32_t equals_types);
/* Test hook: the key events the engine itself raised for the view since the last call, oldest first, into out (room for
 * count); returns how many. Each is vk | WV_MOD_* bits << 8 | 1 << 16 for a key going down | 1 << 17 for one that was
 * down before | 1 << 18 for one kept from the page. */
WV_API int32_t wv_view_test_keys_seen(wv_view* view, int32_t* out, int32_t count);
/* Test hook: the navigation that is open counts as ended while it goes on, so what the old page
 * asks is held when the new document commits. Returns 1 when one was open, else 0. */
WV_API int32_t wv_view_test_end_nav(wv_view* view);
/* Test hook of the page's accelerator table: the command the shim takes for vk with the held
 * WV_MOD_* bits in mods (0 when the page keeps the key). Posts it as the real key does when
 * post is 1, and nothing when it is 0. */
WV_API int32_t wv_view_test_accelerator(wv_view* view, int32_t vk, int32_t mods, int32_t post);
/* Test hook of the picture in picture checks: step 0 takes letter as a report of the
 * page's top document, step 1 as one of its first frame (E_INVALIDARG with none), both
 * through the same code as the page's own. From step 2 on the view takes this process for
 * its browser process. Step 3 opens a window of the engine's class in this process,
 * off-screen and never active, that stands in for a window the engine opened (returns 1).
 * Step 4 returns how many of those windows are still open; step 5 destroys them and ends
 * the standing in. Step 6 opens one that stands in for the picture of a video (returns 1); step 7 closes it as letter
 * says: b by its button "Back to tab", c by another of its buttons, e by Enter with the keyboard on "Back to tab",
 * h with no button. */
WV_API int32_t wv_view_test_pip(wv_view* view, int32_t step, int32_t letter);
/* Test hook: 1 when a button with this name (NULL for none), side units wide and high at x, y in a picture window of
 * w x h, is taken for "Back to tab". */
WV_API int32_t wv_test_picture_button(const uint16_t* name, int32_t x, int32_t y, int32_t side, int32_t w, int32_t h);
/* Test hook: three rects of left, top, right, bottom in, one out: where a picture as large as the second goes when the user
 * had one at the first, with the third as work area. Returns 1 when the second counts as moved from the first. */
WV_API int32_t wv_test_picture_fit(const int32_t* rects, int32_t* out);
/* Test hooks of downloads: the text of a file's Zone.Identifier stream (its length, -1 when
 * there is none), the number of downloads going on, the number of views kept for them. */
WV_API int32_t wv_test_read_mark(const uint16_t* path, uint16_t* out, int32_t capacity);
WV_API int32_t wv_test_downloads_live(void);
/* 1 when the browser's own download window is open on the view, 0 when not, -1 when that cannot be told. */
WV_API int32_t wv_view_test_download_dialog(wv_view* view);
WV_API int32_t wv_test_downloads_parked(void);
#endif
/* Gives the page the keyboard focus. */
WV_API int32_t wv_view_move_focus(wv_view* view);
/* The facts of a request still held (NEW_WINDOW). */
WV_API int32_t wv_new_window_info(wv_view* view, int32_t request, wv_new_window* out);
/* Answers the request with target, a view that has never navigated: the page loads
 * there and the opener gets its window. Returns the HRESULT of handing it over; on a
 * failure the request is blocked. */
WV_API int32_t wv_new_window_open(wv_view* view, int32_t request, wv_view* target);
/* Answers the request with no window: the opener gets null. */
WV_API int32_t wv_new_window_block(wv_view* view, int32_t request);
/* Answers the request with the engine's own window: the page gets what it asked for (a
 * picture in picture window of the document). */
WV_API int32_t wv_new_window_default(wv_view* view, int32_t request);
/* The kind of a held dialog: 0 alert, 1 confirm, 2 prompt, 3 leave; negative when the
 * request is not held. */
WV_API int32_t wv_dialog_kind(wv_view* view, int32_t request);
/* which 0 is the URL of the frame that raised the dialog, 1 a prompt's default text (cut
 * to 2000 units). */
WV_API int32_t wv_dialog_text(wv_view* view, int32_t request, int32_t which, uint16_t* buffer, int32_t capacity);
/* Answers a held dialog once. accept 0 cancels (confirm false, prompt null, leave: stay).
 * A prompt that is accepted gets text, or its default text when text is null. Answering
 * a leave check that the host asked for with wv_view_ask_leave, with accept 0, sends
 * LEAVE 0. */
WV_API int32_t wv_dialog_answer(wv_view* view, int32_t request, int32_t accept, const uint16_t* text);
/* Asks the page whether it may be left, by navigating it to about:blank: a page that
 * objects raises a leave DIALOG (answer it: accept lets it go); LEAVE follows. The probe
 * navigation is always cancelled, so the page keeps its state, and what it holds is
 * answered as a cancel.
 * A page that never answers sends nothing: the host bounds the wait. */
WV_API int32_t wv_view_ask_leave(wv_view* view);
/* The host stopped waiting for the leave check (a page that never answered): a later navigation
 * to about:blank is the user's own and is no more cancelled as a probe. */
WV_API int32_t wv_view_stop_ask(wv_view* view);
/* The user chose to stay on the page (after wv_dialog_answer with accept 0 to a leave DIALOG).
 * Until the user presses something in the page, or the host navigates it, the page's own tries
 * to leave fail and raise no DIALOG; wv_view_ask_leave still does. */
WV_API int32_t wv_view_kept(wv_view* view);
/* Puts goodnet's button in the place of the Chrome Web Store's own on the item pages the view shows from now on
 * (store_button.h). The page can neither press it nor read what it says. WV_EVENT_STORE_BUTTON tells that it stands on an
 * item's page (FOUND), that the page has no place for it (MISSING; a later FOUND takes that back), that the user pressed it (PRESSED; never for a
 * press of a script or of an agent), and that they did while it could not be seen well or had only just come under the mouse
 * (UNCLEAR). wv_store_face says what is on it, as a JSON object with id
 * (the item's), look ("main", "quiet", "busy" or "no"), words, and optionally note, tone ("good", "bad") and percent; it is
 * kept for the next documents. */
enum { WV_STORE_MISSING = 0, WV_STORE_FOUND = 1, WV_STORE_PRESSED = 2, WV_STORE_UNCLEAR = 3 };
WV_API int32_t wv_store_watch(wv_view* view);
WV_API int32_t wv_store_face(wv_view* view, const uint16_t* json);
/* Asks for one OWN_PRESS, at the next press of the user's own in the page: one an agent sent with
 * wv_devtools_call is not told. */
WV_API int32_t wv_view_tell_press(wv_view* view);
/* Asks for the page's current icon as a square of at most size x size pixels (1 to 128), the icon
 * fitted inside it, centred, keeping its proportions, in premultiplied BGRA. A smaller icon comes at
 * its own size, never enlarged. FAVICON_READY with the side follows from the message loop. Asking again before it came drops the earlier answer. */
WV_API int32_t wv_view_request_favicon(wv_view* view, int32_t size);
/* Copies the pixels of the last FAVICON_READY (n x n, rows top to bottom, 0xAARRGGBB,
 * premultiplied) into out, which holds capacity pixels; returns the number copied. */
WV_API int32_t wv_view_favicon_pixels(wv_view* view, uint32_t* out, int32_t capacity);
/* Loads an icon the page declares, by its address (http or https, at most 2048 units), as a square of at most
 * size x size pixels (1 to 128). The engine's own answer above is never larger than 16 pixels, whatever the site
 * has. The page's own network loads it, without credentials, from the cache when it is there, and the page's engine
 * draws an SVG, at the very size. SITE_ICON follows
 * from the message loop; a later call drops this one's answer. */
WV_API int32_t wv_view_load_icon(wv_view* view, const uint16_t* url, int32_t size);
/* Copies the pixels of the last SITE_ICON, as wv_view_favicon_pixels does. */
WV_API int32_t wv_view_site_icon_pixels(wv_view* view, uint32_t* out, int32_t capacity);
/* Test hook: decodes the image file in data as the answer to wv_view_request_favicon is
 * decoded, into out (room for size x size pixels); returns what FAVICON_READY would carry: the side,
 * 0 (no data) or -1 (cannot be used). */
WV_API int32_t wv_test_decode_favicon(const uint8_t* data, int32_t length, int32_t size, uint32_t* out, int32_t capacity);
/* Decodes an image file given as hex text (two digits a byte, as the favicon blob statement gives it)
 * the way a page's icon is decoded (the same WIC path, the same size limits), fitted into at most
 * size x size pixels (1 to 128) in out, which holds capacity pixels. Returns the side, 0 for no data, -1 when it cannot be
 * used, or E_INVALIDARG. Any thread: COM is set up for the call. */
WV_API int32_t wv_icon_decode_hex(const uint16_t* hex, int32_t units, int32_t size, uint32_t* out, int32_t capacity);
/* The icon Windows shows for an app of the Start menu, by its AppUserModelID, as size x size pixels (16 to 256,
 * premultiplied 0xAARRGGBB, rows top to bottom) in out, which holds capacity pixels. Returns size, or a negative
 * HRESULT when there is no such app or no icon. The calling thread needs COM. */
WV_API int32_t wv_app_icon(const uint16_t* app_id, int32_t size, uint32_t* out, int32_t capacity);
/* Writes pixels (w x h, premultiplied 0xAARRGGBB, rows top to bottom) as a PNG (format 0) or a
 * JPEG (1) to path, through a copy beside it that then replaces it. 0, or an HRESULT. Any thread. */
WV_API int32_t wv_image_write(const uint16_t* path, const uint32_t* pixels, int32_t w, int32_t h, int32_t format);
/* Reads the image file at path into out (capacity pixels) as premultiplied 0xAARRGGBB, w and h set;
 * the pixel count, or -1 when it is not an image that fits. */
WV_API int32_t wv_image_read(const uint16_t* path, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* Paints the ready wallpaper which (0 Dunes, 1 Fjord, 2 Aurora, 3 Moss, 4 Peony, 5 Ink) as w x h opaque pixels (at most
 * 4096 each way) into out. 0, or E_INVALIDARG. Any thread. */
WV_API int32_t wv_wallpaper(int32_t which, int32_t w, int32_t h, uint32_t* out);
/* Blurs w x h premultiplied pixels in place, their opacity too, radius (0 to 512) pixels wide. 0, or E_INVALIDARG. Any
 * thread. */
WV_API int32_t wv_image_blur(uint32_t* pixels, int32_t w, int32_t h, int32_t radius);
/* Reads the picture file at path (at most 16384 pixels a side) into out as premultiplied 0xAARRGGBB, scaled down so its
 * longer side is at most most pixels, and turned as the camera noted; w and h are set. With out null only its size is
 * told. The pixel count, or -1. Any thread. */
WV_API int32_t wv_image_fit(const uint16_t* path, int32_t most, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* The same for a picture in memory, given as base64 text of length bytes as DevTools gives a page's, at its own size. */
WV_API int32_t wv_image_unpack(const uint8_t* text, int32_t length, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* The form of a text in which the pages' searches compare: lower case, without the marks of the letters, and every Turkish
 * i as i. Writes at most capacity units to out, with no zero at the end; their number, or -1 when they do not fit. */
WV_API int32_t wv_search_form(const uint16_t* text, uint16_t* out, int32_t capacity);
/* Makes the folder (which must exist) private to the user: the files made in it inherit that. 1 or 0. */
WV_API int32_t wv_store_secure_folder(const uint16_t* folder);
/* The id of the view's browser process; 0 when the view is gone or its browser exited. */
WV_API uint32_t wv_view_browser_pid(wv_view* view);
/* Test hook: calls a DevTools protocol method with its parameters as JSON, without
 * waiting for the result. */
WV_API int32_t wv_view_devtools(wv_view* view, const uint16_t* method, const uint16_t* params_json);
/* Agent mode for a view, set before its first navigation. flags bit 0: the view's
 * navigations (its page's and its frames') are checked and the ones that go to an address
 * the rules refuse are cancelled with NAV_REFUSED. The rules: http and https (a frame also
 * about:, blob: and data:, a page about:blank), and no host on this machine or its network
 * unless bit 1 (allow local) is set: localhost and *.localhost, *.local, IPv4 0/8, 10/8,
 * 127/8, 169.254/16, 172.16/12, 192.168/16 (in any spelling a browser reads, "127.1" and
 * "0x7f.1" too), IPv6 ::1, ::, fc00::/7, fe80::/10 and IPv4 carried in an IPv6 address.
 * Judged on the text of the address. What a name stands for, and every other request, is judged by
 * the proxy of the environment (wv_env_agent_local); a page refused there sends NAV_REFUSED too,
 * between its NAV_START and its NAV_DONE as a failure. */
WV_API int32_t wv_view_set_agent_rules(wv_view* view, int32_t flags);
/* The goodnet:// scheme (content_pages.h). The view's next top-level navigation may start at this
 * goodnet:// page this address names (WebView2 may spell the same page with a slash the host did
 * not write), and no other: the allowance is used up by the next navigation that starts. A redirect to goodnet:// is refused either way. A goodnet page may
 * navigate to goodnet:// without an allowance. */
WV_API int32_t wv_view_allow_internal(wv_view* view, const uint16_t* url);
/* The extension pages (chrome-extension:). The view's next top-level navigation may start at this
 * chrome-extension:// address, and no other: the allowance is used up by the next navigation that
 * starts. Any other chrome-extension:// navigation, top-level or in a frame, is cancelled. */
WV_API int32_t wv_view_allow_extension(wv_view* view, const uint16_t* url);
/* The popup filter of a view: its page and frames stay under the extension root of url (chrome-extension://
 * <id>/). Any other navigation, top-level or in a frame, is cancelled and reported as WV_EVENT_NAV_REFUSED.
 * Refused for an address that is not chrome-extension://. */
WV_API int32_t wv_view_set_popup_filter(wv_view* view, const uint16_t* url);
/* Posts a JSON reply to the main document of a goodnet:// page. Refused unless that page has
 * committed, unless token is the token of that document (the one its message was forwarded with,
 * see WV_EVENT_CONTENT_MESSAGE), and for a text longer than 262144 units. */
WV_API int32_t wv_view_post_json(wv_view* view, const uint16_t* token, const uint16_t* json);
/* The user's Downloads folder as Windows knows it (not the environment): its length in
 * UTF-16 units, written to out (with a terminating zero), or a negative HRESULT. */
WV_API int32_t wv_downloads_folder(uint16_t* out, int32_t capacity);
/* Whether a folder is there: 0 it is, 1 it is not and its drive is, 2 its drive is not. A network
 * path is not looked at, as a server that does not answer would hold the caller; it counts as there. */
WV_API int32_t wv_folder_state(const uint16_t* dir);
/* Whether downloads can be saved in a folder: 0 they can, 1 it is not there, 2 Windows does not let
 * this user add files to it, 3 its path leaves no room for a file name. Nothing is written. */
WV_API int32_t wv_folder_check(const uint16_t* dir);
/* Shows the folder dialog over owner and returns when it is closed, so it is called on a thread of
 * its own with a single-threaded COM apartment. It starts in the folder start, or in the user's
 * Downloads folder when that is not there. options are FILEOPENDIALOGOPTIONS bits. The length of the
 * folder chosen, written to out with a terminating zero; 0 for a cancel, or a negative HRESULT. */
WV_API int32_t wv_pick_folder(void* owner, const uint16_t* title, const uint16_t* start, uint32_t options, uint16_t* out, int32_t capacity);
/* Test hook: the name a download of a view with a download folder is saved under, for a
 * suggested name or path: only the name, no characters Windows refuses, no format or bidi
 * characters, no reserved device name, and ".download" added to names the shell acts on
 * (desktop.ini, .lnk, .url, .scf, .library-ms, .searchConnector-ms). Its length, or a
 * negative HRESULT. */
WV_API int32_t wv_test_plain_file_name(const uint16_t* name, uint16_t* out, int32_t capacity);
/* Test hook: the page rule of wv_view_set_agent_rules for one address: 1 allowed, 0 refused. */
WV_API int32_t wv_agent_url_allowed(const uint16_t* url, int32_t allow_local);
#ifdef WVSHIM_TEST
/* Test hooks of the proxy of an agent's environment. wv_test_agent_name: what a host name stands for,
 * in place of a lookup (IP addresses apart by spaces; one with "!" before it is judged as a public
 * one). wv_test_agent_proxy: the user's proxy settings as Windows writes them; null for the real
 * ones. wv_test_agent_address: 1 for an IP address the proxy judges as local, 0 for a public one, -1
 * for none. wv_test_agent_port: the port of the proxy that runs, 0 for none. */
WV_API int32_t wv_test_agent_port(void);
WV_API void wv_test_agent_name(const uint16_t* host, const uint16_t* addresses);
WV_API void wv_test_agent_proxy(const uint16_t* proxies, const uint16_t* bypass);
WV_API int32_t wv_test_agent_address(const uint16_t* address);
/* Test hook: the goodnet:// answer for a request that is trusted (nonzero: a goodnet page's own, or
 * the document an allowance started) or not. The status goes to status, the header block (UTF-16, with a terminating zero) to
 * headers when it is not null, and the body's length to body_length. Returns the header block's
 * length in units, or a negative HRESULT when headers holds fewer than that plus one. */
WV_API int32_t wv_test_content_answer(const uint16_t* url, int32_t trusted, int32_t* status, uint16_t* headers, int32_t capacity, int32_t* body_length);
/* Test hook: the requests to goodnet:// a view answered with a page (which 0) and refused (which
 * 1). -1 for a closed view. */
WV_API int32_t wv_view_test_content(wv_view* view, int32_t which);
#endif

/* DevTools protocol. The first call or subscription of a view turns on what the shim keeps
 * for it (Target.setAutoAttach with flatten, so the sessions of cross-site frames are
 * tracked); after idle_ms (60 s) without a call the frame sessions are detached, the
 * domains Page, Runtime, DOM and Accessibility are turned off and DEVTOOLS_IDLE is sent.
 * Calls never block and never complete inside a wv_ call.
 *
 * Calls the page itself (session null or empty) or a frame's session (from
 * wv_devtools_sessions), with id > 0 the host chose and does not reuse while it is open.
 * DEVTOOLS_DONE follows from the message loop: after timeout_ms (3 s) with a timeout
 * HRESULT, or with the engine's answer. A Runtime.evaluate with "userGesture":true gives
 * the page the activation it makes for 5 s: until then, or until the user presses the mouse or a
 * key in the page, the view refuses its new windows and leaves any fullscreen it asks for (each
 * logged with OutputDebugString). */
WV_API int32_t wv_devtools_call(wv_view* view, const uint16_t* session, const uint16_t* method, const uint16_t* params_json, int32_t id);
/* Sends the parameters of an event as DEVTOOLS_EVENT (the event must be enabled by its domain). */
WV_API int32_t wv_devtools_subscribe(wv_view* view, const uint16_t* name);
/* The JSON of a finished call or event as UTF-8 (not NUL-terminated, as the engine gave it;
 * a call's answer is the result object itself, a failed call's an object with error), and the
 * call's HRESULT (E_FAIL-like for an engine error, HRESULT_FROM_WIN32(ERROR_TIMEOUT) for a
 * timeout, with no JSON). The bytes stay valid until wv_devtools_free; no copy is made. */
WV_API int32_t wv_devtools_take(wv_view* view, int32_t id, const uint8_t** data, int32_t* length, int32_t* hr);
WV_API void wv_devtools_free(wv_view* view, int32_t id);
/* The tracked sessions of cross-site frames as UTF-8 JSON: [{"sessionId","targetId","type",
 * "url","parent"}]; valid until the next call of this function or a change. */
WV_API int32_t wv_devtools_sessions(wv_view* view, const uint8_t** data, int32_t* length);
/* Bit 0 DevTools is on, bits 1 to 15 the number of frame sessions, bits 16 and up the calls
 * still open. */
WV_API int32_t wv_devtools_state(wv_view* view);
/* The answers of Accessibility.getFullAXTree and getPartialAXTree are cut down by the shim
 * before they are delivered: each node keeps nodeId, ignored, role, name and value (each as
 * its plain value: "role":"button", not the object CDP gives), backendDOMNodeId, childIds, frameId and the focusable, checked and
 * disabled properties (a full tree is 0.7 MB for a medium page and took 23 ms to parse on the
 * host's thread). This is how long the last cut took, in microseconds. */
WV_API int32_t wv_devtools_last_trim_us(wv_view* view);
/* Sets the call timeout and the idle time in milliseconds (0 keeps the value); for tests. */
WV_API int32_t wv_devtools_configure(wv_view* view, int32_t timeout_ms, int32_t idle_ms);

/* Test hook: runs script in the page; SCRIPT brings its result with id. */
WV_API int32_t wv_view_execute_script(wv_view* view, int32_t id, const uint16_t* script);
/* Test hook: serves the files of folder as https://host/ in this view, without the
 * network. */
WV_API int32_t wv_view_map_host(wv_view* view, const uint16_t* host, const uint16_t* folder);
/* The task bar button of a top-level window shows a small icon over its corner (on 1) with
 * the description for screen readers, or none (0). The icon is set once by wv_taskbar_set_icon
 * (an HICON the shim copies). The host calls wv_taskbar_mark again on the system's
 * TaskbarButtonCreated message, since a window's button may be made after the mark. */
WV_API int32_t wv_taskbar_set_icon(void* hicon);
WV_API int32_t wv_taskbar_mark(void* hwnd, int32_t on, const uint16_t* description);
/* Test hook: 1 when the window's mark was set and not cleared, else 0. */
WV_API int32_t wv_test_taskbar_marked(void* hwnd);
/* Where the user last put the picture in picture of a video, in screen pixels (x, y, width, height): 1 and the place in
 * out, or 0 when they never moved one. The next picture goes there. */
WV_API int32_t wv_picture_place(int32_t* out);
/* Gives the place of an earlier run; a width of 0 for none. */
WV_API void wv_picture_set_place(int32_t x, int32_t y, int32_t w, int32_t h);
/* Removes the handlers and closes the controller; WV_EVENT_RELEASED follows from
 * the message loop, after which the view pointer is invalid. */
WV_API void wv_view_close(wv_view* view);

/* The history log (store.cpp): one append-only file, history.log, in a folder only the user can
 * use, owned by one worker thread with the indexes in memory. Requests are numbered by the
 * host; answers are posted to the poster window of the thread that called wv_store_open and
 * reach the callback from its message loop, never inside a wv_store call. A call made while no
 * store is open fails with an HRESULT and does nothing.
 *
 * OPENED (request 0): value 0 ok, 1 new file, 2 a torn tail was cut, 3 a bad record (the
 *   records before it are kept, the old file is set aside as history.log.bad), 4 bad header or
 *   version (set aside, the store is empty), 5 the folder could not be made private (memory
 *   only: nothing is written), 6 the file is locked, or the folder cannot be written (memory
 *   only).
 * ROWS: a query's answer is ready; value = its number of rows; wv_store_rows reads it. A query
 *   a newer one replaced, or that was stopped, answers nothing.
 * DONE: a removal or compaction is over; value 1 done, 0 failed.
 * NOTE: writing stops for the run; value 1 = the disk is full (once per run), 2 = the file could
 *   not be opened again after a rewrite, as another program holds it.
 * DOWNLOADS: the answer to wv_store_downloads is ready (request = its number, value = its rows);
 *   wv_store_rows reads it.
 * VISITS: the answer to wv_store_visits is ready (value = its rows); wv_store_rows reads it. */
typedef void (*wv_store_fn)(void* user, int32_t kind, int32_t request, int32_t value);
enum { WV_STORE_OPENED = 1, WV_STORE_ROWS = 2, WV_STORE_DONE = 3, WV_STORE_NOTE = 4, WV_STORE_DOWNLOADS = 5, WV_STORE_VISITS = 6 };

/* wv_store_compact: what, as bits. */
enum {
    WV_COMPACT_TRIM = 1,            /* visits older than keep_after_ms are dropped */
    WV_COMPACT_DROP_ADDRESSES = 2,  /* addresses whose last visit is older than keep_after_ms go too */
    WV_COMPACT_CLEAR = 4,           /* visits from clear_from_ms to clear_to_ms go, and addresses left with none */
    WV_COMPACT_CLEAN = 8,           /* .bak and .bad are deleted after the swap (CLEAR implies it) */
    WV_COMPACT_CLEAR_DOWNLOADS = 16 /* download rows that began from clear_from_ms to clear_to_ms go (implies CLEAN) */
};

typedef struct wv_store_stats {
    int32_t urls;
    int32_t visits;
    int32_t downloads;
    int32_t compactions;
    int64_t file_bytes;
    int64_t private_bytes;   /* of the whole process */
    int64_t store_bytes;     /* the memory the store itself holds */
    int32_t last_open_us;
    int32_t last_compaction_us;
    /* The parts of the last open: mapping the file, replaying it, the address hash, the indexes. */
    int32_t open_read_us;
    int32_t open_replay_us;
    int32_t open_table_us;
    int32_t open_index_us;
    int32_t stopped_queries;  /* queries a newer one stopped while they ran */
    int32_t index_builds;     /* indexes rebuilt since the open */
} wv_store_stats;

/* Opens (and makes) folder on a worker. Returns 0, or an HRESULT. Any store still open is
 * closed first. */
WV_API int32_t wv_store_open(const uint16_t* folder, wv_store_fn cb, void* user);
/* An address of more than 8192 UTF-8 bytes is refused (E_INVALIDARG) and nothing is written;
 * a title is cut to 512 units. time_ms is kept to the second. transition is Chrome's core
 * value, source 1 browsed and 2 imported; from_url may be null. */
WV_API int32_t wv_store_visit(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, int32_t source, const uint16_t* from_url);
/* An imported visit (format 2), written with the visits before wv_store_import_end(request). key_text names
 * the visit in its source ("browser|profile|visit id"); its import key is the first 16 bytes of the SHA-256 of
 * that text, computed here. A visit whose key is in the log is skipped and nothing is written for it. label is
 * the source's name ("Chrome, Default"), cut to 128 units. The batch is written and flushed when
 * wv_store_import_end runs; a DONE event with value 1 then comes with request, and
 * wv_store_import_counts(request) gives how many visits were added and how many skipped. */
WV_API int32_t wv_store_import(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, const uint16_t* label, const uint16_t* key_text);
WV_API int32_t wv_store_import_end(int32_t request);
WV_API int32_t wv_store_import_counts(int32_t request, int32_t* added, int32_t* skipped);
WV_API int32_t wv_store_title(const uint16_t* url, const uint16_t* title);
/* mode 0 suggest: at most 8 rows ranked by group, frecency and id; 1 recent: at most 10 rows
 * by last visit, newest first (all addresses for an empty text); 2 top: at most 64 rows of every
 * address by frecency, whatever the text; 3 search: at most 100 rows of the addresses the text
 * matches, newest first by last visit. extra_urls: addresses,
 * newline-joined, at most 64, whose frecency is answered too. A new query replaces one that
 * has not started and stops one that runs; a search is neither replaced nor stopped, and stops none. A search
 * matches when every word of the text is in the address or the title, in any order, without regard to case and marks. */
WV_API int32_t wv_store_query(int32_t request, const uint16_t* text, int32_t mode, int64_t now_ms, const uint16_t* extra_urls);
/* The packed answer of a ROWS event, valid until wv_store_free: u32 rows, u32 extras; each row
 * u8 group, u8 flags, i64 id, f64 frecency, u32 visits, u32 typed, u32 host visits, i64 last
 * visit ms, u16 url length, url (UTF-16), u16 title length, title; each extra f64 frecency,
 * u32 host visits, u16 url length, url. Little endian. */
WV_API int32_t wv_store_rows(int32_t request, const uint8_t** data, int32_t* length);
WV_API void wv_store_free(int32_t request);
WV_API int32_t wv_store_remove(int32_t request, const uint16_t* url);
/* A page of visits, newest first (by second, then by place in the file), at most 100 (more is
 * E_INVALIDARG). With has_cursor, only the visits below (cursor_sec, cursor_offset). VISITS
 * follows, and wv_store_rows gives u32 count, u32 epoch (the file's: it goes up on every rewrite of
 * the file, so a place from an older epoch is stale), then per row i64 visit (its place in the
 * file: its id), i64 second, u8 transition, the address (u16 units, UTF-16) and the title. The file
 * is read on the worker, so a visit being written is seen once it is written. */
WV_API int32_t wv_store_visits(int32_t request, int32_t has_cursor, int64_t cursor_sec, int64_t cursor_offset, int32_t limit);
/* Removes the visit at visit (an id from wv_store_visits) when the record there is a visit of the
 * address url at time_sec; otherwise nothing is removed. epoch is the one wv_store_rows gave with
 * the visit's page (0 for none): when the file has been rewritten since, nothing is removed and
 * DONE is 2 (stale). DONE: 1 done (the file is rewritten and the backups go), 0 not found or failed. */
WV_API int32_t wv_store_remove_visit(int32_t request, int64_t visit, const uint16_t* url, int64_t time_sec, int32_t epoch);
/* Writes a download's row (id > 0; the last row of an id wins). The row starts with the time the
 * download began, as i64 ms; the rest is the caller's, up to 4096 bytes in all. flush nonzero
 * writes it to the disk at once (a download that finished or failed). */
WV_API int32_t wv_store_download(int32_t id, const uint8_t* row, int32_t length, int32_t flush);
/* Asks for every download row the log holds (the last row of each id): DOWNLOADS follows, and
 * wv_store_rows gives u32 count, then per row u32 id, u32 length and the row. */
WV_API int32_t wv_store_downloads(int32_t request);
WV_API int32_t wv_store_compact(int32_t request, int64_t keep_after_ms, int64_t clear_from_ms, int64_t clear_to_ms, int32_t what, int32_t max_visits);
/* What the clear with this request removed (visits in its range, addresses left with none,
 * download rows), once it has ended well; each answer can be read once. */
WV_API int32_t wv_store_clear_counts(int32_t request, int32_t* visits, int32_t* addresses, int32_t* downloads);
/* No key was pressed for two seconds (1) or one was (0): a scheduled compaction only runs
 * while idle. */
WV_API void wv_store_idle(int32_t idle);
/* How long history is kept: the scheduled compaction drops the addresses whose last visit is
 * older than this many days, and the visits with them. 0 is no limit, and below 0 (the start) the
 * host has not said: in both nothing goes for its age, only the oldest visits above the cap. */
WV_API void wv_store_keep(int32_t days);
/* Writes what is waiting, flushes and stops the worker; waits up to wait_ms for it. */
WV_API void wv_store_close(int32_t wait_ms);
WV_API int32_t wv_store_stats_read(wv_store_stats* out);
#ifdef WVSHIM_TEST
/* Test builds only (build.ps1 -Test). */
WV_API int32_t wv_store_test_fill(const uint16_t* folder, uint32_t seed, int32_t urls, int32_t visits, int32_t downloads, int64_t now_ms);
/* The next write (1: half a record, then the worker stops as if the process ended) or the next
 * compaction (2: its new file is written and not swapped in, 3: swapped in and the backup not
 * made) ends the worker this way. Returns the stage that was still waiting (0 once it ran). */
WV_API int32_t wv_store_test_abandon(int32_t stage);
WV_API void wv_store_test_stall(int32_t ms);
WV_API int32_t wv_store_test_group(const uint16_t* text, const uint16_t* url, const uint16_t* title);
WV_API void wv_store_test_acl_fail(int32_t on);
/* While on, every write of history records fails as on a full disk. */
WV_API void wv_store_test_disk_full(int32_t on);
/* The store's clock in ms since 1970; 0 is the real one. */
WV_API void wv_store_test_clock(int64_t now_ms);
/* The store's monotonic clock runs this far ahead. */
WV_API void wv_store_test_ahead(int64_t ms);
/* The next swap of a compaction fails with this error, as ReplaceFileW would; with
 * ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 the old file has been moved to .bak first. */
WV_API void wv_store_test_replace_fail(int32_t error);
/* 1: once the next compaction has swapped its file in, the log is held as a virus scanner would,
 * shared for everything, until 0 lets it go. wv_store_test_scanned is 1 while it is held. */
WV_API void wv_store_test_scan(int32_t on);
WV_API int32_t wv_store_test_scanned(void);
/* CRC-32C of the bytes, by the table (1) or the way the store picks (0). */
WV_API uint32_t wv_store_test_crc(const uint8_t* data, int32_t length, int32_t table);
#endif

/* Rewind (rewind.cpp): one file that says which tabs were open when, owned by one worker thread. Answers are posted as the
 * store's are and reach the callback from the message loop of the thread that called wv_rewind_open. All moments are ms since
 * 1970; addresses and titles are UTF-8. A call made while no file is open does nothing (E_NOT_VALID_STATE).
 *
 * OPENED (request 0): value 0 the file can be used (it is made at the first write), 1 another program holds it: nothing is
 *   kept in this run.
 * WEEK: the answer to wv_rewind_read is ready (value = its stays); wv_rewind_week reads it.
 * DONE: a clear, a removal or a wipe is over; value 1 done, 0 failed.
 * LOST: a write failed. What is written after it is dropped until a block begins a run anew. */
typedef void (*wv_rewind_fn)(void* user, int32_t kind, int32_t request, int32_t value);
enum { WV_REWIND_OPENED = 1, WV_REWIND_WEEK = 2, WV_REWIND_DONE = 3, WV_REWIND_LOST = 4 };
/* Opens the file on a worker; its folder must be there. most: how large it may get before the oldest go. */
WV_API int32_t wv_rewind_open(const uint16_t* file, int64_t most, wv_rewind_fn cb, void* user);
/* A block: what changed at one moment. run: 0, or the number of a run of goodnet that begins, in which case every tab there is
 * follows. A tab as it is from now on: place orders the tabs of a window; same: it shows the page it showed. */
WV_API void wv_rewind_begin(int64_t at_ms, int64_t run);
WV_API int32_t wv_rewind_tab(int32_t tab, int32_t window, int32_t flags, double place, const char* url, int32_t url_len, const char* title, int32_t title_len);
WV_API void wv_rewind_same(int32_t tab, int32_t window, int32_t flags, double place);
WV_API int32_t wv_rewind_title(int32_t tab, const char* title, int32_t title_len);
WV_API void wv_rewind_gone(int32_t tab);
WV_API void wv_rewind_slept(int64_t from_ms, int64_t to_ms);
/* The PC's clock was set by so much: all of this run lies that much later. The block's own moment is by the clock before. */
WV_API void wv_rewind_clock(int64_t by_ms);
/* Hashes of the addresses that tabs show and that are not kept; they take the place of those before. */
WV_API void wv_rewind_marks(const uint64_t* marks, int32_t count);
WV_API void wv_rewind_stop(void);
/* Hands the block to the worker, which writes it at once; one with nothing in it says that goodnet is still there. */
WV_API int32_t wv_rewind_write(void);
/* The hash of an address, never 0. */
WV_API uint64_t wv_rewind_hash(const char* url, int32_t url_len);
/* The hashes the last run left; after OPENED. */
WV_API int32_t wv_rewind_marked(uint64_t* out, int32_t capacity);
/* All that is kept, as it is at now_ms. The packed answer, valid until wv_rewind_free: u32 1 (0: the file could not be read), u32
 * runs, naps, steps, stays, bytes of text; each run i64 id, from, until; each nap i64 from, until; each step i64 moment, i64
 * how many tabs from then on; each stay i64 from, until, f64 place, i32 tab, window, run (its index), flags, u32 address, its
 * length, title, its length (places in the text); the text. Little endian. */
WV_API int32_t wv_rewind_read(int32_t request, int64_t now_ms);
WV_API int32_t wv_rewind_week(int32_t request, const uint8_t** data, int32_t* length);
/* Waits up to wait_ms for that answer: 1 when wv_rewind_week has it. WEEK is posted all the same. */
WV_API int32_t wv_rewind_wait(int32_t request, int32_t wait_ms);
WV_API void wv_rewind_free(int32_t request);
/* Takes out what lies from from_ms until to_ms; a page a tab came to in it goes for all of its stay. The file is written anew
 * and no copy of the old one is left. */
WV_API int32_t wv_rewind_clear(int32_t request, int64_t from_ms, int64_t to_ms, int64_t now_ms);
/* Takes out every stay at an address. */
WV_API int32_t wv_rewind_forget(int32_t request, const char* url, int32_t url_len);
/* What lies before keep_from_ms goes. */
WV_API int32_t wv_rewind_tidy(int64_t keep_from_ms);
/* The file goes. A block that begins a run makes a new one. */
WV_API int32_t wv_rewind_wipe(int32_t request);
/* Writes what waits and ends the worker, waiting up to wait_ms for it. */
WV_API void wv_rewind_close(int32_t wait_ms);
WV_API int32_t wv_rewind_stats(int64_t* bytes, int32_t* writes, int32_t* rewrites, int32_t* read_us);
#ifdef WVSHIM_TEST
/* While on: every write fails as on a full disk; a new file is not swapped in. */
WV_API void wv_rewind_test_fail(int32_t disk, int32_t swap);
#endif

/* CRX3 packages (crx.cpp): the parse and the signature check of a Chrome Web Store package.
 * The call touches no WebView2 object, no file and no network, so it may run on any thread.
 * bytes is the whole package; expected_id is the ID asked for (UTF-16, the letters a to p), or
 * null for any ID. reason gets WV_CRX_OK or one refusal. id (33 units) and key_base64 (1024
 * units) are filled for WV_CRX_OK only: the developer key as base64 SPKI, which is the manifest's
 * "key". archive_offset gets the first byte of the zip in bytes. Returns S_OK when the check ran
 * (the verdict included) and E_INVALIDARG for bad arguments. */
enum { WV_CRX_OK = 0, WV_CRX_NOT_CRX = 1, WV_CRX_CHANGED = 2, WV_CRX_OTHER_EXTENSION = 3, WV_CRX_NOT_SIGNED = 4 };
WV_API int32_t wv_crx_verify(const uint8_t* bytes, size_t length, const uint16_t* expected_id, int32_t* reason, uint16_t* id, uint16_t* key_base64, size_t* archive_offset);

/* The download of a Chrome Web Store package (crx_fetch.cpp). id is the extension's ID (32 units,
 * a to p), runtime_version the WebView2 runtime's version (digits and dots). The package streams to
 * staging_file, which must not exist; it is removed unless the download succeeds. The request is
 * the update service's GET with response=redirect: one 302 to clients2.googleusercontent.com
 * (https, the default port, no user name) is followed, and nothing else.
 * The body is capped at 100 MB and the whole download at 60 s. cancel, when not null, is read
 * between chunks; a non-zero value ends the download as WV_FETCH_CANCELLED. percent, when not null, gets how
 * much of the package is here after each chunk, when the server says its size. No cookies are sent.
 * It touches no WebView2 object, so it may run on any thread. result gets one WV_FETCH_* value,
 * status the HTTP status of the package's answer (200 on success), bytes the bytes written.
 * Returns S_OK when the call ran (the outcome included) and E_INVALIDARG for bad arguments. */
enum { WV_FETCH_OK = 0, WV_FETCH_REFUSED = 1, WV_FETCH_TOO_BIG = 2, WV_FETCH_TIMED_OUT = 3, WV_FETCH_CERTIFICATE = 4,
       WV_FETCH_FAILED = 5, WV_FETCH_CANCELLED = 6, WV_FETCH_FILE = 7, WV_FETCH_RATE_LIMITED = 8 };
WV_API int32_t wv_crx_fetch(const uint16_t* id, const uint16_t* runtime_version, const uint16_t* staging_file,
                            volatile int32_t* cancel, volatile int32_t* percent, int32_t* result, int32_t* status, uint64_t* bytes);

/* The update check of a Chrome Web Store package (crx_fetch.cpp): one GET of the Store's update service
 * for id at installed_version, with no redirect followed. The XML answer is copied to out (at most 64 KB);
 * length gets its size. result gets one WV_FETCH_* value, status the HTTP status. It may run on any thread.
 * Returns S_OK when the call ran and E_INVALIDARG for bad arguments. */
WV_API int32_t wv_crx_check(const uint16_t* id, const uint16_t* installed_version, const uint16_t* runtime_version,
                            uint8_t* out, size_t capacity, size_t* length, int32_t* result, int32_t* status);

/* The download of a package from the codebase address of an update answer. The address must be https on
 * the Store's package host with the default port and no user name, and a redirect is refused. The same
 * size cap, deadline, cancel and staging rules as wv_crx_fetch. */
WV_API int32_t wv_crx_fetch_blob(const uint16_t* url, const uint16_t* runtime_version, const uint16_t* staging_file,
                                 volatile int32_t* cancel, int32_t* result, int32_t* status, uint64_t* bytes);

/* The updater's requests (crx_fetch.cpp), with the agent "goodnet-updater" and no cookie. wv_update_get
 * makes one GET of an https address on api.github.com and copies the body (at most 64 KB) to out; length
 * gets its size. A 403 whose X-RateLimit-Remaining is 0 gives WV_FETCH_RATE_LIMITED. wv_update_download
 * makes one GET of an https address on github.com, which must answer
 * with one redirect to objects.githubusercontent.com or release-assets.githubusercontent.com, and streams
 * that address's body into staging_file (which must not exist; removed unless the download succeeds), at
 * most 512 MB and for 10 minutes. Any other redirect is refused. cancel is read between chunks as in
 * wv_crx_fetch. result gets one WV_FETCH_* value, status the HTTP status. Both may run on any thread and
 * return S_OK when the call ran, E_INVALIDARG for bad arguments. */
WV_API int32_t wv_update_get(const uint16_t* url, uint8_t* out, size_t capacity, size_t* length, int32_t* result,
                             int32_t* status);
WV_API int32_t wv_update_download(const uint16_t* url, const uint16_t* staging_file, volatile int32_t* cancel,
                                  int32_t* result, int32_t* status, uint64_t* bytes);

/* Ed25519 verification (RFC 8032) over Monocypher (ed25519.cpp). public_key is 32 bytes, signature 64 bytes,
 * message length bytes (may be 0). Returns 1 when the signature is valid, 0 otherwise. Touches no object. */
WV_API int32_t wv_ed25519_verify(const uint8_t* public_key, const uint8_t* signature, const uint8_t* message,
                                 size_t length);
#ifdef WVSHIM_TEST
/* Test builds only: the signature of message by the key of seed (32 bytes), written to signature (64 bytes).
 * Returns 1 on success. The updater's tests sign their manifests with it; no release build has it. */
WV_API int32_t wv_test_ed25519_sign(const uint8_t* seed, const uint8_t* message, size_t length, uint8_t* signature);
#endif
#ifdef WVSHIM_TEST
/* The scripted transport of wv_crx_fetch in test builds (build.ps1 -Test); no socket is opened.
 * wv_test_fetch_answer queues the answer to the next request: its status, its Location (UTF-16, or
 * null), its body (the bytes, or body_length copies of fill when body is null), the time it takes on
 * the test clock (delay_ms, added to the clock the 60 s deadline reads), and certificate 1 when the
 * engine refuses the server's certificate. A request with no answer queued fails. The requests are
 * recorded; wv_test_fetch_url copies the URL at index when it fits and returns its length in units
 * (-1 for no such request). wv_test_fetch_cancel_after sets the cancel flag once that many body
 * bytes were handed out (-1: never); wv_test_fetch_handed gives the bytes handed out so far.
 * wv_test_fetch_reset clears all of it. */
WV_API void wv_test_fetch_answer(int32_t status, const uint16_t* location, const uint8_t* body, size_t body_length,
                                 uint8_t fill, int32_t delay_ms, int32_t certificate);
WV_API void wv_test_fetch_reset(void);
WV_API int32_t wv_test_fetch_url_count(void);
WV_API int32_t wv_test_fetch_url(int32_t index, uint16_t* out, int32_t capacity);
WV_API void wv_test_fetch_cancel_after(int64_t bytes);
/* Queues a 403 answer that the API's rate limit gives (X-RateLimit-Remaining 0). */
WV_API void wv_test_fetch_rate_limited(void);
WV_API int64_t wv_test_fetch_handed(void);
#endif

/* Read-only SQLite through winsqlite3.dll (sqlite_ro.cpp), for the import. The DLL is loaded from the
 * system folder only; a missing DLL or function gives WV_SQLRO_MISSING. Every database is opened
 * read-only, with immutable=1 when no -wal or -journal file sits beside it. statement is one of the
 * WV_SQLRO_* numbers below, and any other gives WV_SQLRO_FAILED. after and limit are bound as parameters
 * 1 and 2 of the paged statements; limit is capped at 1000 rows. The rows go to out as text: fields are
 * separated by U+001F, each row ends with U+001E, a text field is cut at 1024 units (the blob statement's at
 * 65536), and control characters
 * become spaces. length gets the units written and rows the number of rows. A call stops after 15 s.
 * It touches no WebView2 object and no file but path, so it may run on any thread (a synchronous call,
 * an exception to the shim's thread rule). result gets one WV_SQLRO_* value. Returns S_OK when the call
 * ran and E_INVALIDARG for bad arguments. */
enum { WV_SQLRO_OK = 0, WV_SQLRO_MISSING = 1, WV_SQLRO_FAILED = 2, WV_SQLRO_TOO_BIG = 3 };
enum { WV_SQLRO_CHROMIUM_COUNTS = 1, WV_SQLRO_CHROMIUM_VISITS = 2, WV_SQLRO_FIREFOX_COUNTS = 3, WV_SQLRO_FIREFOX_VISITS = 4,
       WV_SQLRO_CHROMIUM_VISITS_TYPED = 5, WV_SQLRO_FIREFOX_VISITS_TYPED = 6, WV_SQLRO_FAVICON_MAPS = 7,
       WV_SQLRO_FAVICON_BITMAPS = 8, WV_SQLRO_FAVICON_BLOB = 9 };
/* The Favicons statements (Chromium's icon tables): maps (rowid, page address, icon id), bitmaps (rowid, icon id,
 * width, height, byte length), and the blob, which gives one bitmap of at most 32 KB by its rowid (after) as
 * hex in one field of up to 65536 units (the text statements cut at 1024). */
WV_API int32_t wv_sqlite_read(const uint16_t* path, int32_t statement, int64_t after, int32_t limit,
                              uint16_t* out, size_t capacity, size_t* length, int32_t* rows, int32_t* result);
#ifdef WVSHIM_TEST
/* Test seams (build.ps1 -Test). wv_test_sqlite_make runs sql (UTF-16) on the database at path, read-write,
 * creating it when needed. With wal not 0 the database is put in WAL mode and closed without a checkpoint,
 * so its committed rows stay in the -wal file. wv_test_sqlite_dll_dir makes the loader look in dir (null:
 * the system folder again) and forgets the DLL loaded so far, so the next read loads it again.
 * wv_test_sqlite_loaded_path copies the path of the loaded DLL to out and returns its length in units, or
 * -1 when no DLL is loaded. */
WV_API int32_t wv_test_sqlite_make(const uint16_t* path, const uint16_t* sql, int32_t wal);
WV_API void wv_test_sqlite_dll_dir(const uint16_t* dir);
WV_API int32_t wv_test_sqlite_loaded_path(uint16_t* out, int32_t capacity);
#endif

/* Default browser registration in HKCU (registry.cpp). Keys are relative to HKCU\Software. The writes take
 * only goodnet's own keys (Classes\goodnetHTML, Clients\StartMenuInternet\goodnet, and the goodnet value of
 * RegisteredApplications); any other key, the user's choice keys included, gives WV_REG_REFUSED.
 * wv_reg_set writes a REG_SZ value; name "" is the key's default value. wv_reg_remove_tree removes a key
 * and everything under it, and wv_reg_remove_value removes the goodnet value of RegisteredApplications; a
 * key or value that is not there is not an error. wv_reg_user_choice reads the ProgId for scheme (http or https)
 * and never writes: from UserChoiceLatest\ProgId when that holds one, else from UserChoice. It gives
 * WV_REG_MISSING when neither has the value.
 * The calls are synchronous and touch no WebView2 object: they run on the UI thread. */
enum { WV_REG_OK = 0, WV_REG_REFUSED = 1, WV_REG_FAILED = 2, WV_REG_MISSING = 3 };
WV_API int32_t wv_reg_set(const uint16_t* key, const uint16_t* name, const uint16_t* data);
WV_API int32_t wv_reg_remove_tree(const uint16_t* key);
WV_API int32_t wv_reg_remove_value(const uint16_t* key, const uint16_t* name);
WV_API int32_t wv_reg_user_choice(const uint16_t* scheme, uint16_t* out, size_t capacity, size_t* length);
#ifdef WVSHIM_TEST
/* Test seams. wv_test_registry_root moves every call above under Software\<name>; name must start with
 * goodnet-test- and hold no path or wildcard character, or WV_REG_REFUSED. wv_test_registry_drop deletes that
 * root with everything under it and goes back to production (refused when no test root is set).
 * wv_test_registry_write sets a REG_SZ value under the test root without the scope rule. wv_test_registry_dump
 * writes every REG_SZ value under the test root as "key TAB name TAB data LF" and returns its length in units,
 * or -1 when no test root is set or the text does not fit. */
WV_API int32_t wv_test_registry_root(const uint16_t* name);
WV_API int32_t wv_test_registry_drop(void);
WV_API int32_t wv_test_registry_write(const uint16_t* key, const uint16_t* name, const uint16_t* data);
WV_API int32_t wv_test_registry_dump(uint16_t* out, size_t capacity);
#endif

/* Browser extensions of the normal profile (extensions.cpp). Only the normal environment takes
 * them: a private or an agent environment gets E_INVALIDARG and nothing runs. Each answer comes
 * from the message loop, never from inside the call.
 * wv_ext_add loads the unpacked folder; the callback gets the ID WebView2 gives it (32 letters,
 * a to p) and the result. wv_ext_list calls cb once per extension with kind 0 (id, name, value =
 * 1 when enabled) and then once with kind 1, id and name null, value the result. wv_ext_remove
 * takes the extension with that ID out of the profile: the callback gets S_OK when it was removed,
 * S_FALSE when no extension has that ID (nothing is removed), and E_PENDING is returned at once
 * while a remove of the same ID has not answered. */
typedef void (*wv_ext_add_fn)(void* user, const uint16_t* id, int32_t hr);
typedef void (*wv_ext_list_fn)(void* user, int32_t kind, const uint16_t* id, const uint16_t* name, int32_t value);
typedef void (*wv_ext_remove_fn)(void* user, int32_t hr);
WV_API int32_t wv_ext_add(wv_env* env, const uint16_t* folder, wv_ext_add_fn cb, void* user);
WV_API int32_t wv_ext_list(wv_env* env, wv_ext_list_fn cb, void* user);
WV_API int32_t wv_ext_remove(wv_env* env, const uint16_t* id, wv_ext_remove_fn cb, void* user);
/* An extension's popup: a view of the normal environment under parent_hwnd, allowed the one
 * chrome-extension:// address url and sent to it before cb runs (wv_view_ready_fn). Refused for any
 * environment but the normal one with extensions. Destroyed with wv_view_close as any view. */
WV_API int32_t wv_ext_popup_view(wv_env* env, void* parent_hwnd, const uint16_t* url, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user);
#ifdef WVSHIM_TEST
/* Test seams (build.ps1 -Test). which 0 takes the Web Store's publisher key as the accepted one
 * again; 1 or 2 takes that test publisher key (see wv_test_crx_key_spki). */
WV_API int32_t wv_test_crx_publisher(int32_t which);
/* The SubjectPublicKeyInfo of a test key: role 0 is a developer key (which 0 to 2), role 1 a
 * publisher key (which 1 to 3). */
WV_API int32_t wv_test_crx_key_spki(int32_t role, int32_t which, uint8_t* out, size_t capacity, size_t* length);
/* A CRX3 whose archive is the given bytes, signed by developer key 'developer' (0 to 2) and, when
 * publisher is not 0, by publisher key 'publisher' (1 to 3). */
WV_API int32_t wv_test_crx_build(const uint8_t* archive, size_t archive_length, int32_t developer, int32_t publisher, uint8_t* out, size_t capacity, size_t* length);
#endif

/* What a screen reader hears of a window's frame (uia.cpp). wv_ui_object answers WM_GETOBJECT, or gives -1 for a
 * question that is not for it. The window then gets WV_UI_ASK whenever its things are wanted, which it answers with
 * wv_ui_tree before it returns, and WV_UI_ACT (wParam the id, lParam 1 to press the thing, 0 to give it the focus).
 * wv_ui_tree's data is one record after another: int32 id (not 0), int32 the index of its parent before it or -1, int32
 * control type, int32 flags (WV_UI_*), uint64 the window its place is in, int32 x, y, width and height in pixels of
 * that window's client area, then the name and the value, each an int32 length and its UTF-16 units.
 * wv_ui_heard says whether anyone listens, wv_ui_focus that the thing has the focus now, wv_ui_say reads a line out,
 * and wv_ui_gone lets go of a window that ends. */
#define WV_UI_ASK 0x8051
#define WV_UI_ACT 0x8052
enum { WV_UI_ENABLED = 1, WV_UI_FOCUSABLE = 2, WV_UI_FOCUSED = 4, WV_UI_ON = 8, WV_UI_PRESS = 16, WV_UI_CHOICE = 32, WV_UI_TOGGLE = 64, WV_UI_VALUE = 128 };
WV_API int64_t wv_ui_object(void* hwnd, uint64_t wp, int64_t lp);
WV_API int32_t wv_ui_tree(void* hwnd, const uint8_t* data, int32_t length);
WV_API int32_t wv_ui_heard(void* hwnd);
WV_API void wv_ui_focus(void* hwnd, int32_t id);
WV_API void wv_ui_say(void* hwnd, const uint16_t* text);
WV_API void wv_ui_gone(void* hwnd);
#ifdef WVSHIM_TEST
/* A screen reader of the tests' own: walks the window's things on a thread of its own, presses the one called press ("" for
 * none), and gives a line for each: spaces for its depth, its control type, name and states. */
WV_API void wv_ui_test_walk(void* hwnd, const uint16_t* press);
WV_API int32_t wv_ui_test_walked(uint16_t* out, int32_t capacity);
/* It listens to the window from now on; what it was told so far ("said <words>", "focus <name>"), -1 until it listens. */
WV_API void wv_ui_test_listen(void* hwnd);
WV_API int32_t wv_ui_test_told(uint16_t* out, int32_t capacity);
#endif

#ifdef __cplusplus
}
#endif

#endif
