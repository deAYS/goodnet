/* A C API over WebView2. Strings are UTF-16 and end with a zero; int32_t results are HRESULTs.
 * Call it on the thread of wv_env_create, which must run a message loop: callbacks come from there, never inside a call. */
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

/* Bits of a KEY_PRESS value; with neither the key was Ctrl+K. */
enum { WV_KEY_F1 = 0x1000000, WV_KEY_S = 0x2000000 };

/* Navigation ids only go up, and NAV_START, COMMIT and NAV_DONE arrive in the order the engine raised them.
 * A request the host has not answered (window, dialog, permission) is refused when the page navigates or the view closes. */
enum {
    /* SOURCE: text the new URL, "" for data:; value 1 for a change inside the document. HISTORY: bit 1 back, bit 2 forward.
     * NAV_DONE: bit 0 success, bits 1 to 30 the id; text the HTTP status (below 0 a web error), a space, the URL. */
    WV_EVENT_SOURCE = 1, WV_EVENT_TITLE = 2, WV_EVENT_NAV_DONE = 3, WV_EVENT_HISTORY = 4,
    /* FOCUS: 1 got it, 0 lost it. ZOOM: the factor in thousandths.
     * TAB_OUT: 1 past the last element, 0 before the first; the page keeps the focus until the host moves it. */
    WV_EVENT_FOCUS = 5, WV_EVENT_ACCELERATOR = 6, WV_EVENT_TAB_OUT = 7, WV_EVENT_ZOOM = 8,
    /* NAV_START: value the id, text n (new), b (history) or r (reload), then p POST, u by the user, d redirect, " URL".
     * COMMIT: value the id, negative for the engine's error page. NEW_WINDOW: value the held request, text the URL. */
    WV_EVENT_NAV_START = 9, WV_EVENT_COMMIT = 10, WV_EVENT_NEW_WINDOW = 11,
    /* SCRIPT: value the id, text the result as JSON, "" when it failed.
     * CERT_ERROR: text the URL whose certificate failed, of the page or a resource. */
    WV_EVENT_CLOSE_REQUESTED = 12, WV_EVENT_SCRIPT = 13, WV_EVENT_CERT_ERROR = 14,
    /* DIALOG: value the held request, text its message. LEAVE: 1 the page may be left, 0 the user stays. PROCESS_FAILED:
     * 0 the browser is gone (only wv_view_close works), 1 the page's process, 2 the page hangs, 3 another process. */
    WV_EVENT_DIALOG = 15, WV_EVENT_LEAVE = 16, WV_EVENT_PROCESS_FAILED = 17,
    /* DIALOG_GONE: this held dialog was cancelled, so do not answer it. FAVICON: the icon changed; it can come often.
     * FAVICON_READY: value the side in pixels, 0 no icon, -1 one that cannot be used. */
    WV_EVENT_DIALOG_GONE = 18, WV_EVENT_FAVICON = 19, WV_EVENT_FAVICON_READY = 20,
    /* BUSY: all bits in use: 1 HID, 2 USB, 4 serial, 8 Bluetooth, 16 capture, 32 WebRTC, 64 edited text, 128 download,
     * 256 picture in picture, 512 text edited in a frame, 1024 files given, 2048 camera and 4096 microphone recording. */
    WV_EVENT_AUDIO = 21, WV_EVENT_BUSY = 22, WV_EVENT_DEVTOOLS_DONE = 23,
    /* DEVTOOLS_EVENT: value an id below 0 for wv_devtools_take, text "<event> <session>". DEVTOOLS_IDLE: it was let go.
     * NAV_REFUSED: an address the agent's rules refuse: value the navigation's id, 0 for a frame's, text the URL. */
    WV_EVENT_DEVTOOLS_EVENT = 24, WV_EVENT_DEVTOOLS_IDLE = 25, WV_EVENT_NAV_REFUSED = 26,
    /* HIST_LIST: value the id, text the current index, then an address a line, oldest first; "" when unknown.
     * KEY_PRESS: the page got the key: value press id << 1 | 1 with a document, plus WV_KEY_F1 or WV_KEY_S. */
    WV_EVENT_DEVTOOLS_SESSIONS = 27, WV_EVENT_HIST_LIST = 28, WV_EVENT_KEY_PRESS = 29,
    /* KEY_VERDICT: value press id << 8 | 'U' the page did not use the key, 'H' it prevented it, 'S' it stopped it.
     * CONTENT_MESSAGE: a goodnet:// page's, 1 from its main document; text address, token and message, a line each. */
    WV_EVENT_KEY_VERDICT = 30, WV_EVENT_CONTENT_MESSAGE = 31,
    /* A page asks for a permission: value the request id, text the origin. It waits for wv_permission_answer. */
    WV_EVENT_PERMISSION = 32,
    /* A page wants its context menu: value the request id, text JSON of the target and the default items (x, y in pixels).
     * It waits for wv_context_menu_answer. */
    WV_EVENT_CONTEXT_MENU = 33,
    /* The answer to the last wv_view_load_icon: value the side in pixels, 0 or less when it cannot be used. */
    WV_EVENT_SITE_ICON = 34,
    /* The held permission request value was denied, as the frame that asked is gone.
     * Not sent when the whole page goes (NAV_START, COMMIT, PROCESS_FAILED). */
    WV_EVENT_PERMISSION_GONE = 35,
    /* The page went full screen (1) or left it (0). It fills the view only; the window is the host's to change. */
    WV_EVENT_FULL_SCREEN = 36,
    /* The user pressed the mouse, the screen or a key in the page, asked for with wv_view_tell_press. */
    WV_EVENT_OWN_PRESS = 37,
    /* The colour at the top edge of the page, 0xRRGGBB (wv_watch_top): once for each document and after a lasting change. */
    WV_EVENT_TOP = 38,
    /* "Back to tab" was pressed in the engine's picture window of a video. Not sent when it closes in any other way. */
    WV_EVENT_PICTURE_BACK = 41,
    /* A Chrome Web Store page asked the engine to add an extension after a click: text its ID as the page gave it.
     * The engine's own download of it was cancelled. */
    WV_EVENT_STORE_ADD = 40,
    /* goodnet's button on a Chrome Web Store page (wv_store_watch): value a WV_STORE_*, text the ID of the item. */
    WV_EVENT_STORE_BUTTON = 42,
    /* Ctrl alone went down in the page: a shortcut may follow. */
    WV_EVENT_CTRL_DOWN = 43,
    /* The host's own script in a page (wv_view_watch) posted something: text is what follows its tag. */
    WV_EVENT_KEPT = 44,
    /* The answer to a volume call: value WV_VOLUME_* bits, 0 when no document could be asked. It can come again. */
    WV_EVENT_VOLUME = 46,
    /* A field for a name or a sign-in (wv_view_names): value the frame's number, 0 for the page. Text, a line each:
     * the document's address, the mouse's x and y in the view in pixels, the word of names_script.h. */
    WV_EVENT_NAMES = 58,
    /* A key the list of names has went down (wv_view_names_list): value its virtual key. The page does not see it. */
    WV_EVENT_NAMES_KEY = 59,
    /* The script of the hidden parts told something: text is JSON (hide_script.h). */
    WV_EVENT_HIDE_TOLD = 54,
    /* The answer to a wv_view_hide_call: value its id, text the script's answer, "" without a page to ask. */
    WV_EVENT_HIDE_SAID = 55,
    /* The script of a marked page told something: text is JSON (news_script.h). */
    WV_EVENT_NEWS_TOLD = 56,
    /* The answer to a wv_view_news_call: value its id, text the script's answer, "" without a page to ask. */
    WV_EVENT_NEWS_SAID = 57,
    /* The page began to share a screen, a window or a tab the user chose. */
    WV_EVENT_SCREEN_SHARED = 62,
    WV_EVENT_RELEASED = 99
};

/* x, y, w, h are DIPs of the opener's monitor. popup: the page gave window features. pip: it asked for picture in picture.
 * background and shift: the click asks for a background tab or a new window. shift is never set for an agent's click. */
typedef struct wv_new_window {
    int32_t user_initiated, has_position, has_size, x, y, w, h, background, popup, pip, shift;
} wv_new_window;

/* Exactly these keys are held. WV_MOD_REPEAT is no key: the command also runs for the key's auto-repeat. */
enum { WV_MOD_CTRL = 1, WV_MOD_SHIFT = 2, WV_MOD_ALT = 4, WV_MOD_REPEAT = 8 };

typedef void (*wv_env_ready_fn)(void* user, wv_env* env, int32_t hr);
typedef void (*wv_view_ready_fn)(void* user, wv_view* view, int32_t hr);
/* kind 0: the browser exited normally, 1: it failed or was ended. */
typedef void (*wv_env_exit_fn)(void* user, int32_t kind);
typedef void (*wv_event_fn)(void* user, int32_t kind, int32_t value, const uint16_t* text);
/* data, valid during the call: per process id, kind (0 browser, 1 renderer, 2 utility, 4 GPU), n, then n triples of
 * frame id, parent id (0 for a main frame) and frame kind (1 main, 2 iframe). count is 0 when the read failed. */
typedef void (*wv_process_infos_fn)(void* user, const int32_t* data, int32_t count, int32_t hr);

/* ERROR_FILE_NOT_FOUND without a runtime, ERROR_INSUFFICIENT_BUFFER when the version does not fit, both as HRESULT. */
WV_API int32_t wv_runtime_version(uint16_t* buffer, int32_t capacity);

/* More arguments for the browsers started from now on; NULL or "" for none. */
WV_API int32_t wv_env_arguments(const uint16_t* text);

/* cb runs once later when this returns S_OK. Bits: 1 extensions may run, 2 an agent's (its pages paint while covered),
 * 4 private: InPrivate views only, no extensions, no engine log, and crash reports are deleted. */
WV_API int32_t wv_env_create(const uint16_t* data_dir, int32_t extensions_enabled, wv_env_ready_fn cb, void* user);
WV_API void wv_env_release(wv_env* env);
/* The proxy of an agent's environment refuses this PC and its network unless on is set. Turned off, such connections end.
 * Off at first. E_INVALIDARG for any other environment. */
WV_API int32_t wv_env_agent_local(wv_env* env, int32_t on);
/* cb runs once when the browser exits, also at a normal quit. Releasing the environment cancels it. */
WV_API int32_t wv_env_on_exit(wv_env* env, wv_env_exit_fn cb, void* user);
/* cb runs once later with the browser's processes, never after the environment is released. Fails when it cannot ask. */
WV_API int32_t wv_env_process_infos(wv_env* env, wv_process_infos_fn cb, void* user);
/* Clears WV_CLEAR_* data the profile made from from_ms to to_ms (ms since 1970). Needs no view.
 * cb runs once later, ok 1 when it worked. Fails for a private or agent environment. */
enum { WV_CLEAR_SITE_DATA = 1, WV_CLEAR_CACHE = 2, WV_CLEAR_DOWNLOADS = 4, WV_CLEAR_PASSWORDS = 8, WV_CLEAR_FORMS = 16 };
/* Whether the engine offers to save passwords, and to keep and fill forms, now and in later pages. Off at first.
 * With passwords off it still fills those it has. E_INVALIDARG for a private or agent environment. */
WV_API int32_t wv_env_fill(wv_env* env, int32_t passwords, int32_t forms);
/* What the view's profile has of these: bit 0 passwords, bit 1 forms; -1 when unknown. */
WV_API int32_t wv_view_filling(wv_view* view);
/* While on, a hidden view keeps the browser alive without other views, so sign-ins of the session last.
 * Off at first. E_INVALIDARG for an agent's environment. */
WV_API int32_t wv_env_stay(wv_env* env, int32_t on);
typedef void (*wv_env_clear_fn)(void* user, int32_t ok);
WV_API int32_t wv_env_clear(wv_env* env, int32_t kinds, int64_t from_ms, int64_t to_ms, wv_env_clear_fn cb, void* user);
/* The id of the main frame as the process list names it. It can change with a navigation, so read it each time. */
WV_API int32_t wv_view_frame_id(wv_view* view, uint32_t* id);

/* cb runs once later when this returns S_OK, with the view or null and the error. Events start after that. */
WV_API int32_t wv_view_create(wv_env* env, void* parent_hwnd, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user);
WV_API int32_t wv_view_navigate(wv_view* view, const uint16_t* url);
WV_API int32_t wv_view_go_back(wv_view* view);
WV_API int32_t wv_view_go_forward(wv_view* view);
WV_API int32_t wv_view_reload(wv_view* view);
/* Asks for the engine's list of places: a HIST_LIST with this id follows, in the order asked. */
WV_API int32_t wv_history_read(wv_view* view, int32_t id);
/* Stops the navigation and the page's loading. */
WV_API int32_t wv_view_stop(wv_view* view);
/* Physical pixels, client coordinates of the parent. */
WV_API int32_t wv_view_set_bounds(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
/* Writes x, y, w, h (client pixels of the parent) and whether it is shown (1 or 0) to out. */
WV_API int32_t wv_view_get_bounds(wv_view* view, int32_t* out);
WV_API int32_t wv_view_parent_moved(wv_view* view);
/* The child window that holds a browser window's views; its region rounds the page's corners. rgb is its background.
 * Null on failure. A view made while it is hidden stays hidden. */
WV_API void* wv_frame_create(void* parent_hwnd, uint32_t rgb);
/* Added to a radius: the upper left or right corner stays square, where the toolbar joins the page. */
#define WV_SQUARE_LEFT 0x1000
#define WV_SQUARE_RIGHT 0x2000
/* Moves and sizes the frame in the parent's client pixels and rounds its corners. */
WV_API int32_t wv_frame_place(void* frame, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius);
/* Leaves parts of the frame to the host to draw and click: left and top pixels of its edges, and a rounded hole.
 * 0 for none; it stays until the next call. */
WV_API int32_t wv_frame_cut(void* frame, int32_t left, int32_t top, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius);
/* Moves a picture of the page over the window while the frame is hidden (page_move.cpp).
 * Every place is x, y, w, h and the corners' radius in the parent's client pixels. */
typedef struct wv_move wv_move;
/* Takes the picture for a move that may come soon, on a thread of its own; wv_move_begin can use it for 0.5 s.
 * Null for places drops it. */
WV_API void wv_move_ready(void* top, void* frame, const int32_t* places);
/* places: now, then at the end. ring_rgb: the card's edge, its width in the upper byte (0 for 1). cap: null or a toolbar
 * in one colour with the page's top. Null and an error in hr when it fails: then place the page at once. */
WV_API wv_move* wv_move_begin(void* top, void* frame, void* dxgi_device, const int32_t* places, uint32_t ring_rgb, const int32_t* cap, int32_t* hr);
/* Gives the cap another colour on the way. */
WV_API int32_t wv_move_tint(wv_move* move, uint32_t rgb);
/* Moves to the end (there 1) or back (0), turning wait_ms from now. at: a time of wv_move_clock, 0 for now;
 * two pages that move together get the same. */
WV_API int32_t wv_move_go(wv_move* move, int32_t there, int32_t ms, double wait_ms, double at);
WV_API double wv_move_clock(void);
/* Fades the old picture out (shown 0) once the page has drawn its new size, or in again (1). */
WV_API int32_t wv_move_still(wv_move* move, int32_t shown, int32_t ms);
/* Puts a move whose two places are the same at place, for an edge pulled by the mouse. wide: the hidden frame's width,
 * at whose right edge the page is cut. Seen with wv_move_show, for all moves of the window at once. */
WV_API int32_t wv_move_pull(wv_move* move, const int32_t* place, int32_t wide);
WV_API int32_t wv_move_show(wv_move* move);
/* Whether the live page has the layout of its end place (1, as at first) or of the old picture (0).
 * Say it with each size the view gets on the way. */
WV_API int32_t wv_move_laid(wv_move* move, int32_t there);
/* The page has a video at now (x, y, w, h in its pixels) that plays on over the old picture and goes to end; null: guessed.
 * Fails for a video that a smaller page would cut off. */
WV_API int32_t wv_move_video(wv_move* move, const int32_t* now, const int32_t* end);
/* Keeps a copy of the video in its place while the page is laid out anew, until wv_move_video_seen says where it is.
 * The page must stay as it is until then (its Date.now()); for a late copy the old picture's video is used. */
WV_API int32_t wv_move_video_hold(wv_move* move, double until);
/* How long taking such a copy lasts, about, in ms. */
WV_API int32_t wv_move_print_ms(wv_move* move);
/* Where the live page has the video now; null for nowhere. */
WV_API int32_t wv_move_video_seen(wv_move* move, const int32_t* now);
/* The video ends elsewhere than was said and goes there in ms. */
WV_API int32_t wv_move_video_end(wv_move* move, const int32_t* end, int32_t ms);
/* Shows the frame again under the moved picture. Free the move some frames later. */
WV_API int32_t wv_move_land(wv_move* move);
WV_API void wv_move_free(wv_move* move);
/* Gives a mouse message to the page's window at that place while the page was hidden for a move, and shows it again.
 * 0 when there is none. */
WV_API int32_t wv_frame_mouse(void* frame, uint32_t msg, uint64_t wp, int64_t lp);
WV_API void wv_frame_set_color(void* frame, uint32_t rgb);
WV_API void wv_frame_show(void* frame, int32_t visible);
/* What the frame shows now, 0xAARRGGBB, top row first, transparent outside its shape. Without out only the size. */
WV_API int32_t wv_frame_pixels(void* frame, uint32_t* out, int32_t capacity, int32_t* width, int32_t* height);

/* 1 when nobody can see the window: opaque windows cover it on every display, or it is on another virtual desktop.
 * Does not look at minimized windows. */
WV_API int32_t wv_window_covered(void* hwnd);
/* Posts the message whenever wv_window_covered may have changed; 0 ends it. */
WV_API void wv_covered_watch(void* hwnd, uint32_t message);
WV_API void wv_frame_destroy(void* frame);
/* The agent stage: a tool window far off every screen, never activated. Null on failure.
 * Views on it count as visible, so they paint and answer DevTools as if on screen. */
WV_API void* wv_stage_create(int32_t w, int32_t h);
WV_API void wv_stage_destroy(void* stage);
/* Moves the view into another window. The host then sets its bounds in the new parent's client pixels. */
WV_API int32_t wv_view_set_parent(wv_view* view, void* parent_hwnd);
/* Shows or hides the page. A hidden page is throttled, but its events still arrive. */
WV_API int32_t wv_view_set_visible(wv_view* view, int32_t visible);
/* Low (1): the page's process gives back its memory and goes on running. Set 0 before the page is shown again. */
WV_API int32_t wv_view_set_memory_low(wv_view* view, int32_t low);
/* 1 at the low level, 0 at the usual one, -1 when unknown. */
WV_API int32_t wv_view_get_memory_low(wv_view* view);
/* Mutes the page's sound; it stays muted across navigations. */
WV_API int32_t wv_view_set_muted(wv_view* view, int32_t muted);
/* The page's volume in percent; 100 leaves the page alone. Apart from a mute. Not for an agent's view.
 * next: only documents to come, else the shown one too. wv_view_ask_volume: S_FALSE and no VOLUME without the script. */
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
/* Test hook. 0: percent for the next documents, 1: may a document have the script, 2: count as heard, 3: as the engine
 * says, 5: does the engine mute the page. */
WV_API int32_t wv_view_test_volume(wv_view* view, int32_t step);
#endif
/* Whether NAMES events come from the page and its frames. Off at first. S_FALSE for a private or agent's page. */
WV_API int32_t wv_view_names(wv_view* view, int32_t on);
/* goodnet's list of names is up for a field of this frame: 1, 2 with a row lit, 0 no more.
 * While up it takes Up, Down and Escape, with a row lit also Enter and Shift+Delete. */
WV_API int32_t wv_view_names_list(wv_view* view, int32_t frame, int32_t state);
/* Says something to the script: frame 0 the page, a number that frame, -1 all. The page cannot hear it. */
WV_API int32_t wv_view_names_say(wv_view* view, int32_t frame, const uint16_t* text);
/* 1 when a window of the engine's own (its list of passwords or form entries) touches this part of the view, in pixels. */
WV_API int32_t wv_view_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
#ifdef WVSHIM_TEST
/* Test hook: where the mouse is in every view, in pixels from its corner; below 0 the real one again. */
WV_API void wv_test_names_mouse(int32_t x, int32_t y);
/* Test hook: a window that stands in for one of the engine's lists, at a place of the view; x below 0 takes it away. */
WV_API int32_t wv_test_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h);
#endif
/* Stops the page's use of the camera (2048) or microphone (4096), in its frames too. It may ask again. */
WV_API int32_t wv_view_stop_capture(wv_view* view, int32_t what);
/* 1 when the view is InPrivate (an agent's always is), 0 when not, -1 when unknown. */
WV_API int32_t wv_view_is_private(wv_view* view);
/* Test hook: private views fail to get their InPrivate options (1), or no longer (0). */
WV_API void wv_test_fail_private_options(int32_t on);
/* Test hook: getDisplayMedia of later views answers with an empty canvas, or refuses for {no: 1}. Nothing is captured. */
WV_API void wv_test_made_up_screen(void);
/* Test hook: how the environment was made, in the bits of wv_env_create. */
WV_API int32_t wv_test_env_flags(wv_env* env);
/* Saves the view's downloads in dir, an existing folder, without any window; null or "" for the default.
 * The name is made plain, and numbered when it exists. A download without a usable name is cancelled. */
WV_API int32_t wv_view_set_download_dir(wv_view* view, const uint16_t* dir);

/* row, valid during the call: i64 start ms, end ms (0 while it runs), bytes (0 unknown), received; u8 state, flags;
 * URL, page, path, type (u16 units + UTF-16); i64 view token; u8 the engine's reason, more flags. */
typedef void (*wv_download_fn)(void* user, int32_t handle, const uint8_t* row, int32_t length);
/* Flags: 1 private, 2 agent, 4 no Mark of the Web, 8 waits for the security check, 16 risky type, 32 stalled at full size,
 * 64 no view for its window, 128 connection lost for good. More flags: 1 kept its part's name, 2 its file was in use. */
WV_API int32_t wv_downloads_set_handler(wv_download_fn fn, void* user);
/* While on, each download but an agent's asks where to save: id, suggested name, owner the window for the dialog or 0.
 * Automatic downloads of one origin ask once a minute; the others follow that answer. */
typedef void (*wv_ask_fn)(void* user, int32_t id, const uint16_t* name, int64_t owner);
WV_API int32_t wv_downloads_set_ask(wv_ask_fn fn, void* user);
WV_API int32_t wv_downloads_asking(int32_t on);
/* Answers an ask once. path: the file to save to (an existing one is replaced), "" as the browser would, null cancels. */
WV_API int32_t wv_download_answer(int32_t id, const uint16_t* path);
/* The number that names the view in a download's row. */
WV_API int64_t wv_view_token(wv_view* view);
/* Where files are saved from the next view on: an existing folder; null or "" for the user's Downloads folder. */
WV_API int32_t wv_downloads_set_folder(const uint16_t* dir);
/* action: 0 pause, 1 resume, 2 cancel. Fails for a download that is over.
 * States of a row: 0 in progress, 1 paused, 2 interrupted, 3 complete, 4 cancelled, 5 failed. */
WV_API int32_t wv_download_control(int32_t handle, int32_t action);
/* Settles a download an earlier run left, by its row's path and start: 0 nothing is there, 1 its part is deleted,
 * 2 the whole file was there and got its name, written to out. */
WV_API int32_t wv_download_settle(const uint16_t* path, int64_t start_ms, uint16_t* out, int32_t capacity);
/* Opens the engine's own window, where a file waits for its security check (flag 8), on a view the user can see.
 * Without one it opens once there is one. */
WV_API int32_t wv_download_review(int32_t handle);
/* Downloads an http or https address again in the normal profile, by a hidden view that runs no script.
 * referrer may be null. A page that is no download shows nothing. Fails for a private or agent environment. */
WV_API int32_t wv_downloads_retry(wv_env* env, const uint16_t* url, const uint16_t* referrer);
/* Opens a file as a double click does, without waiting for the shell's warning. Fails unless it is a plain file on a
 * drive that carries ZoneId=3 in its mark. A risky type also needs anyway. */
WV_API int32_t wv_open_file(const uint16_t* path, int32_t anyway);
/* Shows a file selected in its folder. The path is checked as above, but not the mark. */
WV_API int32_t wv_show_in_folder(const uint16_t* path);
enum {
    WV_BIN_DONE = 0, /* it went where it was asked to */
    WV_BIN_GONE = 1, /* there is no such file any more */
    WV_BIN_NONE = 2, /* the file's drive has no Recycle Bin (or the user turned it off): nothing was done */
    WV_BIN_FAILED = 3 /* it could not be moved: another program holds it, or the folder does not allow it */
};
/* Moves a file to the Recycle Bin, never deleting it for good, and waits up to 10 s. out: its place in the bin. */
WV_API int32_t wv_recycle_file(const uint16_t* path, uint16_t* out, int32_t capacity);
/* Moves a file from that place back to path, unless a file is there again. */
WV_API int32_t wv_unrecycle_file(const uint16_t* bin_path, const uint16_t* path);
/* Drags a file out of the window to be copied; returns when the drag is over. S_FALSE without the mouse button held. */
WV_API int32_t wv_drag_file(void* hwnd, const uint16_t* path);
#ifdef WVSHIM_TEST
/* Test hook: the file that such a drag names, and its length. */
WV_API int32_t wv_test_drag_data(const uint16_t* path, uint16_t* out, int32_t capacity);
#endif
/* 1 when a file of this name can run programs (its last extension, without trailing dots and spaces).
 * Such a download is left to the engine's own window (flag 16). */
WV_API int32_t wv_download_risky_type(const uint16_t* name);
/* The one list of risky extensions, separated by spaces: its length, or minus the room needed when it does not fit. */
WV_API int32_t wv_download_risky_types(uint16_t* out, int32_t capacity);
/* The colour where the page paints nothing, 0xAARRGGBB, always opaque.
 * A page with text but no background gets white instead of a dark colour, as its text is black. */
WV_API int32_t wv_view_set_background(wv_view* view, uint32_t argb);
/* prefers-color-scheme for the view's whole profile: 0 the system's, 1 light, 2 dark. */
WV_API int32_t wv_profile_set_color_scheme(wv_view* view, int32_t scheme);
/* The profile's colour scheme as above, or -1 when it cannot be read. */
WV_API int32_t wv_profile_get_color_scheme(wv_view* view);
/* The non-default permissions of an origin such as "https://example.com": cb runs once later with count values, pairs of
 * kind (COREWEBVIEW2_PERMISSION_KIND, such as 1 microphone, 2 camera) and state (1 allow, 2 deny). */
typedef void (*wv_permissions_fn)(void* user, const int32_t* data, int32_t count, int32_t hr);
WV_API int32_t wv_view_permissions(wv_view* view, const uint16_t* origin, wv_permissions_fn cb, void* user);
/* Sets one permission of an origin, 0 for the default. cb runs once later, ok 1 when it was set. */
typedef void (*wv_permission_set_fn)(void* user, int32_t ok);
WV_API int32_t wv_view_set_permission(wv_view* view, int32_t kind, const uint16_t* origin, int32_t state, wv_permission_set_fn cb, void* user);
/* The kind of a held permission request, -1 when it is not held. Downloads are never held. */
WV_API int32_t wv_permission_kind(wv_view* view, int32_t request);
/* Allows (1) or denies (0) a held request; E_INVALIDARG when it is not held.
 * save 0 asks the engine not to store the answer, for a private window. */
WV_API int32_t wv_permission_answer(wv_view* view, int32_t request, int32_t allow, int32_t save);
/* Answers a held context menu once: command above 0 runs that default item, 0 nothing, below 0 shows the engine's menu.
 * E_INVALIDARG when it is not held. */
WV_API int32_t wv_context_menu_answer(wv_view* view, int32_t request, int32_t command);
/* Windows' suggestions for a misspelled word, best first, a line each: the text's length, 0 for none, or an error.
 * Nothing is sent or stored. */
WV_API int32_t wv_spelling(const uint16_t* word, int32_t most, uint16_t* out, int32_t capacity);
/* Sets the zoom, 0.25 to 5.0 (1.0 is 100 %). ZOOM follows. */
WV_API int32_t wv_view_set_zoom(wv_view* view, double factor);
/* Shows the browser's print dialog. */
WV_API int32_t wv_view_print_ui(wv_view* view);
/* The key a shortcut means: VK_OEM_PLUS for a key that types + or = on a layout without one, else vk. mods: WV_MOD_*. */
WV_API int32_t wv_plus_key(int32_t vk, int32_t mods);
/* Shows or hides the browser's find bar. */
WV_API int32_t wv_view_find_ui(wv_view* view, int32_t show);
/* The keys the host takes from the page, replacing the last table: vk | modifiers << 16 | command (1 to 127) << 24.
 * They come as ACCELERATOR, a repeat only with WV_MOD_REPEAT. VK_MENU without modifiers is Alt tapped alone. */
WV_API int32_t wv_view_set_accelerators(wv_view* view, const int32_t* keys, int32_t count);
/* Ends the page's full screen, whatever the page does with document.exitFullscreen. */
WV_API int32_t wv_view_leave_full_screen(wv_view* view);
/* Whether all views tell the colour at the top of their pages (WV_EVENT_TOP), never private ones. Off at first.
 * A page that is already there tells it once and follows it from its next document on. */
WV_API void wv_watch_top(int32_t on);
/* A script for the views that ask for it (wv_view_watch) and for every agent's view. It runs before the page's own.
 * What it posts with tag in front comes as WV_EVENT_KEPT. Set it once, before the first view. */
WV_API void wv_watch_script(const uint16_t* script, const uint16_t* tag);
/* Puts that script into the view's next documents, or takes it out. The shown one is not touched. */
WV_API int32_t wv_view_watch(wv_view* view, int32_t on);
/* The hidden parts of a site (hide_script.h). book: a list of the host's, not 0. site: the host in small letters without
 * www. and port. rules: a JSON array, NULL or "" for none. Shown pages take them at once; other sites get no script. */
WV_API int32_t wv_hide_rules(int32_t book, const uint16_t* site, const uint16_t* rules);
/* The book of the view, 0 for none. Not for an agent's view. */
WV_API int32_t wv_view_hide_book(wv_view* view, int32_t book);
/* Calls goodnetHide.<call> in the shown page, which gets the script if needed. HIDE_SAID follows with the id. */
WV_API int32_t wv_view_hide_call(wv_view* view, int32_t id, const uint16_t* call);
#ifdef WVSHIM_TEST
/* Test hook: whether the next documents get the script (0), whether the shown one has it (1). */
WV_API int32_t wv_view_test_hide(wv_view* view, int32_t step);
/* Test hook: Windows takes this many ms longer to give a picture of the page. */
WV_API void wv_test_top_late(int32_t ms);
/* Test hook: the engine gets the script for a site with rules this many ms later. */
WV_API void wv_test_hide_late(int32_t ms);
/* Test hook: whether the shown document has the script of wv_view_news_call. */
WV_API int32_t wv_view_test_news(wv_view* view);
#endif
/* Calls goodnetNews.<call> in the shown page, which gets the script if needed. NEWS_SAID follows with the id.
 * Not for an agent's view or a page of goodnet's. */
WV_API int32_t wv_view_news_call(wv_view* view, int32_t id, const uint16_t* call);
/* Takes that script out of the shown page. */
WV_API int32_t wv_view_news_end(wv_view* view);
/* 0 only when Windows knows that there is no way to the internet. */
WV_API int32_t wv_online(void);
/* Forgets a lone Alt that waits for its release. Call it on a mouse press into the page. */
WV_API int32_t wv_view_cancel_alt(wv_view* view);
#ifdef WVSHIM_TEST
/* Test hook: steps 0 Alt down, 1 focus lost, 2 focus gained, 3 Alt up (1 when a lone Alt would have sent its command). */
WV_API int32_t wv_view_test_alt(wv_view* view, int32_t step);
/* Test hook of the keys a page may use. 0: a press, arg 1 Alt, 2 repeat, 4 Shift, 8 Win, 16 navigating, 32 F1, 64 Ctrl+S.
 * 1: a verdict arg, 2: us until the verdict, 3: a verdict with a wrong nonce, 4: the key script off or on. */
WV_API int32_t wv_view_test_key(wv_view* view, int32_t step, int32_t arg);
/* Test hook: the layout wv_plus_key sees: has it a plus key (-1: the real one), and what types + and = (vk | 256 Shift). */
WV_API void wv_test_layout(int32_t plus, int32_t plus_types, int32_t equals_types);
/* Test hook: the key events the engine raised since the last call; returns how many.
 * Each is vk | WV_MOD_* << 8 | 1 << 16 going down | 1 << 17 was down before | 1 << 18 kept from the page. */
WV_API int32_t wv_view_test_keys_seen(wv_view* view, int32_t* out, int32_t count);
/* Test hook: counts the open navigation as ended while it goes on. 1 when one was open. */
WV_API int32_t wv_view_test_end_nav(wv_view* view);
/* Test hook: the command the accelerator table has for vk and mods, 0 for none. post 1 sends it as the real key does. */
WV_API int32_t wv_view_test_accelerator(wv_view* view, int32_t vk, int32_t mods, int32_t post);
/* Test hook of picture in picture: 0 takes letter as a report of the page, 1 of its first frame. 3 opens a stand-in window,
 * 4 counts them, 5 destroys them. 6 opens a stand-in for a video's picture, 7 closes it by the button letter names. */
WV_API int32_t wv_view_test_pip(wv_view* view, int32_t step, int32_t letter);
/* Test hook: 1 when a button with this name and place in a picture window of w x h counts as "Back to tab". */
WV_API int32_t wv_test_picture_button(const uint16_t* name, int32_t x, int32_t y, int32_t side, int32_t w, int32_t h);
/* Test hook: where a picture as large as the second rect goes when the last was at the first, with the third as work area.
 * 1 when the second counts as moved from the first. A rect is left, top, right, bottom. */
WV_API int32_t wv_test_picture_fit(const int32_t* rects, int32_t* out);
/* Test hook: the text of a file's Zone.Identifier stream; its length, -1 without one. */
WV_API int32_t wv_test_read_mark(const uint16_t* path, uint16_t* out, int32_t capacity);
WV_API int32_t wv_test_downloads_live(void);
/* 1 when the engine's own download window is open on the view, 0 when not, -1 when unknown. */
WV_API int32_t wv_view_test_download_dialog(wv_view* view);
WV_API int32_t wv_test_downloads_parked(void);
#endif
/* Gives the page the keyboard focus. */
WV_API int32_t wv_view_move_focus(wv_view* view);
/* The facts of a held NEW_WINDOW request. */
WV_API int32_t wv_new_window_info(wv_view* view, int32_t request, wv_new_window* out);
/* Loads a held request in target, a view that has never navigated. When that fails the request is blocked. */
WV_API int32_t wv_new_window_open(wv_view* view, int32_t request, wv_view* target);
/* Refuses a held request: the opener gets null. */
WV_API int32_t wv_new_window_block(wv_view* view, int32_t request);
/* Lets the engine open its own window for a held request, for a picture in picture window of the document. */
WV_API int32_t wv_new_window_default(wv_view* view, int32_t request);
/* The kind of a held dialog: 0 alert, 1 confirm, 2 prompt, 3 leave; below 0 when it is not held. */
WV_API int32_t wv_dialog_kind(wv_view* view, int32_t request);
/* which 0: the URL of the frame that raised it, 1: a prompt's default text (at most 2000 units). */
WV_API int32_t wv_dialog_text(wv_view* view, int32_t request, int32_t which, uint16_t* buffer, int32_t capacity);
/* Answers a held dialog once; accept 0 cancels. A prompt takes text, or its default when text is null.
 * Refusing a leave check of wv_view_ask_leave sends LEAVE 0. */
WV_API int32_t wv_dialog_answer(wv_view* view, int32_t request, int32_t accept, const uint16_t* text);
/* Asks the page whether it may be left, by a navigation to about:blank that is always cancelled. LEAVE follows, maybe
 * after a leave DIALOG. A page that hangs never answers, so the host bounds the wait. */
WV_API int32_t wv_view_ask_leave(wv_view* view);
/* The host gave up waiting for the leave check: a later about:blank is the user's own. */
WV_API int32_t wv_view_stop_ask(wv_view* view);
/* The user chose to stay. Until they press something in the page or the host navigates, the page cannot leave by itself
 * and raises no DIALOG for it. */
WV_API int32_t wv_view_kept(wv_view* view);
/* Puts goodnet's button in place of the Chrome Web Store's (store_button.h). The page can neither press it nor read it.
 * MISSING: the page has no place for it; a later FOUND takes that back. UNCLEAR: pressed while it was not well visible. */
enum { WV_STORE_MISSING = 0, WV_STORE_FOUND = 1, WV_STORE_PRESSED = 2, WV_STORE_UNCLEAR = 3 };
WV_API int32_t wv_store_watch(wv_view* view);
/* What the button shows, as JSON: id, look ("main", "quiet", "busy", "no"), words, maybe note, tone and percent. */
WV_API int32_t wv_store_face(wv_view* view, const uint16_t* json);
/* Asks for one OWN_PRESS at the user's next press in the page. An agent's press does not count. */
WV_API int32_t wv_view_tell_press(wv_view* view);
/* Asks for the page's icon as a square of at most size (1 to 128) pixels, never enlarged. FAVICON_READY follows.
 * Asking again drops an answer still on its way. */
WV_API int32_t wv_view_request_favicon(wv_view* view, int32_t size);
/* Copies the pixels of the last FAVICON_READY, premultiplied 0xAARRGGBB, top row first. Returns how many. */
WV_API int32_t wv_view_favicon_pixels(wv_view* view, uint32_t* out, int32_t capacity);
/* Loads an icon the page names (http or https) at up to size (1 to 128) pixels: the engine's own is never above 16.
 * The page loads it, without credentials. SITE_ICON follows; a later call drops this answer. */
WV_API int32_t wv_view_load_icon(wv_view* view, const uint16_t* url, int32_t size);
/* Copies the pixels of the last SITE_ICON as wv_view_favicon_pixels does. */
WV_API int32_t wv_view_site_icon_pixels(wv_view* view, uint32_t* out, int32_t capacity);
/* Test hook: decodes an image file as an icon is decoded. Returns the side, 0 without data, -1 when it cannot be used. */
WV_API int32_t wv_test_decode_favicon(const uint8_t* data, int32_t length, int32_t size, uint32_t* out, int32_t capacity);
/* Decodes an icon file given as hex to at most size (1 to 128) pixels. Any thread.
 * Returns the side, 0 without data, -1 when it cannot be used, or E_INVALIDARG. */
WV_API int32_t wv_icon_decode_hex(const uint16_t* hex, int32_t units, int32_t size, uint32_t* out, int32_t capacity);
/* The icon of a Start menu app by its AppUserModelID, premultiplied 0xAARRGGBB, size 16 to 256.
 * Returns size, or an error below 0. The thread needs COM. */
WV_API int32_t wv_app_icon(const uint16_t* app_id, int32_t size, uint32_t* out, int32_t capacity);
/* Writes premultiplied 0xAARRGGBB pixels as a PNG (0) or JPEG (1), through a copy that then replaces path. Any thread. */
WV_API int32_t wv_image_write(const uint16_t* path, const uint32_t* pixels, int32_t w, int32_t h, int32_t format);
/* Reads an image file as premultiplied 0xAARRGGBB. The pixel count, or -1 when it is no image that fits. */
WV_API int32_t wv_image_read(const uint16_t* path, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* Paints a ready wallpaper (0 Dunes, 1 Fjord, 2 Aurora, 3 Moss, 4 Peony, 5 Ink), at most 4096 pixels a side. Any thread. */
WV_API int32_t wv_wallpaper(int32_t which, int32_t w, int32_t h, uint32_t* out);
/* Blurs premultiplied pixels in place; radius 0 to 512 pixels. Any thread. */
WV_API int32_t wv_image_blur(uint32_t* pixels, int32_t w, int32_t h, int32_t radius);
/* Reads a picture (at most 16384 pixels a side) as premultiplied 0xAARRGGBB, upright, its longer side at most most pixels.
 * The pixel count, or -1; without out only the size. Any thread. */
WV_API int32_t wv_image_fit(const uint16_t* path, int32_t most, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* The same for a picture in memory at its own size, as base64 text of length bytes. */
WV_API int32_t wv_image_unpack(const uint8_t* text, int32_t length, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h);
/* The form the pages' searches compare: lower case, no accents, every Turkish i as i.
 * The number of units written, without a zero at the end, or -1 when it does not fit. */
WV_API int32_t wv_search_form(const uint16_t* text, uint16_t* out, int32_t capacity);
/* Makes an existing folder private to the user; new files in it inherit that. 1 or 0. */
WV_API int32_t wv_store_secure_folder(const uint16_t* folder);
/* The id of the view's browser process; 0 when it is gone. */
WV_API uint32_t wv_view_browser_pid(wv_view* view);
/* Test hook: calls a DevTools method without waiting for the result. */
WV_API int32_t wv_view_devtools(wv_view* view, const uint16_t* method, const uint16_t* params_json);
/* Agent mode, set before the first navigation. Bit 0: only http, https and about:blank, and no local host by its text, else
 * NAV_REFUSED; bit 1: local ones too. What a name stands for is judged by the proxy (wv_env_agent_local). */
WV_API int32_t wv_view_set_agent_rules(wv_view* view, int32_t flags);
/* Lets the view's next navigation start at this goodnet:// page, once; without it only a goodnet page may go there.
 * A redirect to goodnet:// is always refused. */
WV_API int32_t wv_view_allow_internal(wv_view* view, const uint16_t* url);
/* Lets the view's next navigation start at this chrome-extension:// address, once. Any other one there is cancelled. */
WV_API int32_t wv_view_allow_extension(wv_view* view, const uint16_t* url);
/* Keeps the view and its frames under the root of url, a chrome-extension:// address; anything else sends NAV_REFUSED. */
WV_API int32_t wv_view_set_popup_filter(wv_view* view, const uint16_t* url);
/* Posts JSON to a goodnet:// page, at most 262144 units. Refused unless the page has committed and token is its own
 * (CONTENT_MESSAGE brings it). */
WV_API int32_t wv_view_post_json(wv_view* view, const uint16_t* token, const uint16_t* json);
/* The user's Downloads folder as Windows knows it: its length, or an error below 0. */
WV_API int32_t wv_downloads_folder(uint16_t* out, int32_t capacity);
/* 0 the folder is there, 1 it is not, 2 its drive is not. A network path counts as there, as asking could hang. */
WV_API int32_t wv_folder_state(const uint16_t* dir);
/* 0 downloads can be saved there, 1 no such folder, 2 no right to add files, 3 the path is too long. Writes nothing. */
WV_API int32_t wv_folder_check(const uint16_t* dir);
/* Shows the folder dialog and waits, so call it on a thread of its own with an STA. options: FILEOPENDIALOGOPTIONS bits.
 * It starts in start or the Downloads folder. The length of the choice, 0 for a cancel, or an error below 0. */
WV_API int32_t wv_pick_folder(void* owner, const uint16_t* title, const uint16_t* start, uint32_t options, uint16_t* out, int32_t capacity);
/* Test hook: the name a download is saved under: no character Windows refuses, no format or bidi character, no device
 * name, and ".download" added to names the shell acts on (desktop.ini, .lnk, .url, .scf, ...). */
WV_API int32_t wv_test_plain_file_name(const uint16_t* name, uint16_t* out, int32_t capacity);
/* Test hook: whether the page rule of wv_view_set_agent_rules allows an address. */
WV_API int32_t wv_agent_url_allowed(const uint16_t* url, int32_t allow_local);
#ifdef WVSHIM_TEST
/* Test hook: the port of the agent's proxy that runs, 0 for none. */
WV_API int32_t wv_test_agent_port(void);
/* Test hook: what a host name stands for, instead of a lookup: IP addresses apart by spaces, "!" before a public one. */
WV_API void wv_test_agent_name(const uint16_t* host, const uint16_t* addresses);
/* Test hook: the user's proxy settings as Windows writes them; null for the real ones. */
WV_API void wv_test_agent_proxy(const uint16_t* proxies, const uint16_t* bypass);
/* Test hook: 1 for an address the proxy judges as local, 0 for a public one, -1 for none. */
WV_API int32_t wv_test_agent_address(const uint16_t* address);
/* Test hook: the goodnet:// answer to a trusted or untrusted request.
 * Returns the length of its headers, or an error below 0 when they do not fit. */
WV_API int32_t wv_test_content_answer(const uint16_t* url, int32_t trusted, int32_t* status, uint16_t* headers, int32_t capacity, int32_t* body_length);
/* Test hook: how many goodnet:// requests the view served (which 0) or refused (1); -1 for a closed view. */
WV_API int32_t wv_view_test_content(wv_view* view, int32_t which);
#endif

/* Calls a DevTools method of the page (session null) or a frame's session. id is above 0 and not in use.
 * DEVTOOLS_DONE follows, after 3 s as a timeout. After 60 s without a call DevTools is let go (DEVTOOLS_IDLE). */
WV_API int32_t wv_devtools_call(wv_view* view, const uint16_t* session, const uint16_t* method, const uint16_t* params_json, int32_t id);
/* Sends an event as DEVTOOLS_EVENT; its domain must be enabled. */
WV_API int32_t wv_devtools_subscribe(wv_view* view, const uint16_t* name);
/* The JSON of a finished call or event, UTF-8 without a zero at the end, valid until wv_devtools_free.
 * hr: the call's result; ERROR_TIMEOUT as HRESULT, without JSON, for a timeout. */
WV_API int32_t wv_devtools_take(wv_view* view, int32_t id, const uint8_t** data, int32_t* length, int32_t* hr);
WV_API void wv_devtools_free(wv_view* view, int32_t id);
/* The sessions of cross-site frames as JSON (sessionId, targetId, type, url, parent), valid until they change. */
WV_API int32_t wv_devtools_sessions(wv_view* view, const uint8_t** data, int32_t* length);
/* Bit 0 DevTools is on, bits 1 to 15 the frame sessions, bits 16 and up the calls still open. */
WV_API int32_t wv_devtools_state(wv_view* view);
/* How long the last cut of an accessibility tree took, in us. The shim cuts these answers down to what the host uses,
 * as a full tree is 0.7 MB for a medium page. */
WV_API int32_t wv_devtools_last_trim_us(wv_view* view);
/* For tests: the call timeout and the idle time in ms; 0 keeps the value. */
WV_API int32_t wv_devtools_configure(wv_view* view, int32_t timeout_ms, int32_t idle_ms);

/* Test hook: runs script in the page; SCRIPT brings its result with id. */
WV_API int32_t wv_view_execute_script(wv_view* view, int32_t id, const uint16_t* script);
/* Test hook: serves the files of folder as https://host/ in this view, without the network. */
WV_API int32_t wv_view_map_host(wv_view* view, const uint16_t* host, const uint16_t* folder);
/* A small icon over the window's task bar button, with a description for screen readers. The icon is set once and copied.
 * Mark again on TaskbarButtonCreated, as the button may be made after the mark. */
WV_API int32_t wv_taskbar_set_icon(void* hicon);
WV_API int32_t wv_taskbar_mark(void* hwnd, int32_t on, const uint16_t* description);
/* Test hook: 1 when the window's mark is set. */
WV_API int32_t wv_test_taskbar_marked(void* hwnd);
/* Where the user last put a video's picture, in screen pixels (x, y, width, height); 0 when they never moved one. */
WV_API int32_t wv_picture_place(int32_t* out);
/* Gives the place of an earlier run; width 0 for none. */
WV_API void wv_picture_set_place(int32_t x, int32_t y, int32_t w, int32_t h);
/* Closes the view. RELEASED follows from the message loop; the pointer is invalid after that. */
WV_API void wv_view_close(wv_view* view);

/* ROWS, DOWNLOADS and VISITS: value the rows, read with wv_store_rows. DONE: 1 done, 0 failed.
 * NOTE: writing stopped for this run: 1 the disk is full, 2 the file could not be opened again. */
typedef void (*wv_store_fn)(void* user, int32_t kind, int32_t request, int32_t value);
/* OPENED: 0 ok, 1 new file, 2 a torn tail was cut, 3 a bad record and 4 a bad header (old file kept as history.log.bad),
 * 5 the folder cannot be made private and 6 the file is locked or read-only (both: memory only). */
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
    /* The parts of the last open, in us: mapping, replay, the address hash, the indexes. */
    int32_t open_read_us;
    int32_t open_replay_us;
    int32_t open_table_us;
    int32_t open_index_us;
    int32_t stopped_queries;  /* queries a newer one stopped while they ran */
    int32_t index_builds;     /* indexes rebuilt since the open */
} wv_store_stats;

/* Opens (and makes) folder on a worker; a store still open is closed first. Answers come from this thread's message
 * loop. Without an open store every other call fails and does nothing. */
WV_API int32_t wv_store_open(const uint16_t* folder, wv_store_fn cb, void* user);
/* Refuses an address above 8192 UTF-8 bytes and cuts a title to 512 units. time_ms is kept to the second.
 * transition: Chrome's core value. source: 1 browsed, 2 imported. from_url may be null. */
WV_API int32_t wv_store_visit(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, int32_t source, const uint16_t* from_url);
/* Adds an imported visit to the batch. key_text names it in its source; one already in the log is skipped.
 * label: the source's name, at most 128 units. */
WV_API int32_t wv_store_import(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, const uint16_t* label, const uint16_t* key_text);
/* Writes and flushes the batch; DONE with 1 follows, and then the counts can be read. */
WV_API int32_t wv_store_import_end(int32_t request);
WV_API int32_t wv_store_import_counts(int32_t request, int32_t* added, int32_t* skipped);
WV_API int32_t wv_store_title(const uint16_t* url, const uint16_t* title);
/* mode 0 suggest: 8 rows by group, frecency, id. 1 recent: 10 by last visit. 2 top: 64 by frecency. 3 search: 100, newest
 * first, with every word. extra_urls: up to 64, a line each, scored too. A query replaces the last one, but no search. */
WV_API int32_t wv_store_query(int32_t request, const uint16_t* text, int32_t mode, int64_t now_ms, const uint16_t* extra_urls);
/* Valid until wv_store_free: u32 rows, u32 extras; a row: u8 group, u8 flags, i64 id, f64 frecency, u32 visits, typed and
 * host visits, i64 last ms, URL, title (u16 length + UTF-16); an extra: f64 frecency, u32 host visits, URL. */
WV_API int32_t wv_store_rows(int32_t request, const uint8_t** data, int32_t* length);
WV_API void wv_store_free(int32_t request);
WV_API int32_t wv_store_remove(int32_t request, const uint16_t* url);
/* Visits newest first, at most 100, below the cursor when given. VISITS follows; the rows are u32 count, u32 epoch, then
 * i64 visit (its id), i64 second, u8 transition, address, title. An id is stale once the epoch has changed. */
WV_API int32_t wv_store_visits(int32_t request, int32_t has_cursor, int64_t cursor_sec, int64_t cursor_offset, int32_t limit);
/* Removes one visit, only if the record at visit is of url at time_sec. epoch: the one of its page, 0 for none.
 * DONE: 1 removed (the file is rewritten, the backups go), 0 not found or failed, 2 the epoch is stale. */
WV_API int32_t wv_store_remove_visit(int32_t request, int64_t visit, const uint16_t* url, int64_t time_sec, int32_t epoch);
/* Writes a download's row, at most 4096 bytes: i64 ms when it began, then the caller's own. The last row of an id wins.
 * flush writes it to the disk at once. */
WV_API int32_t wv_store_download(int32_t id, const uint8_t* row, int32_t length, int32_t flush);
/* Asks for the last row of every download. DOWNLOADS follows; the rows are u32 count, then u32 id, u32 length, the row. */
WV_API int32_t wv_store_downloads(int32_t request);
WV_API int32_t wv_store_compact(int32_t request, int64_t keep_after_ms, int64_t clear_from_ms, int64_t clear_to_ms, int32_t what, int32_t max_visits);
/* What a finished clear removed: visits, addresses left without any, download rows. Can be read once. */
WV_API int32_t wv_store_clear_counts(int32_t request, int32_t* visits, int32_t* addresses, int32_t* downloads);
/* Whether the user is idle (no key for two seconds): a scheduled compaction runs only then. */
WV_API void wv_store_idle(int32_t idle);
/* How many days history is kept. 0 for no limit, below 0 (at first) not said yet: then only the cap drops old visits. */
WV_API void wv_store_keep(int32_t days);
/* Writes what waits, flushes and stops the worker, waiting up to wait_ms. */
WV_API void wv_store_close(int32_t wait_ms);
WV_API int32_t wv_store_stats_read(wv_store_stats* out);
#ifdef WVSHIM_TEST
/* Test builds only. */
WV_API int32_t wv_store_test_fill(const uint16_t* folder, uint32_t seed, int32_t urls, int32_t visits, int32_t downloads, int64_t now_ms);
/* Test hook: the worker ends as in a crash: 1 half a record written, 2 a compaction before its swap, 3 after the swap.
 * Returns the stage still waiting, 0 once it ran. */
WV_API int32_t wv_store_test_abandon(int32_t stage);
WV_API void wv_store_test_stall(int32_t ms);
WV_API int32_t wv_store_test_group(const uint16_t* text, const uint16_t* url, const uint16_t* title);
WV_API void wv_store_test_acl_fail(int32_t on);
/* While on, every write fails as on a full disk. */
WV_API void wv_store_test_disk_full(int32_t on);
/* Sets the store's clock in ms since 1970; 0 for the real one. */
WV_API void wv_store_test_clock(int64_t now_ms);
/* The store's monotonic clock runs this far ahead. */
WV_API void wv_store_test_ahead(int64_t ms);
/* The next swap of a compaction fails with this error of ReplaceFileW. */
WV_API void wv_store_test_replace_fail(int32_t error);
/* After the next compaction's swap the log is held open as a virus scanner would, until 0.
 * wv_store_test_scanned: 1 while it is held. */
WV_API void wv_store_test_scan(int32_t on);
WV_API int32_t wv_store_test_scanned(void);
/* CRC-32C of the bytes, by the table (1) or as the store picks (0). */
WV_API uint32_t wv_store_test_crc(const uint8_t* data, int32_t length, int32_t table);
#endif

/* OPENED: 0 usable, 1 another program holds the file, so nothing is kept. WEEK: value the stays (wv_rewind_week).
 * DONE: 1 done, 0 failed. LOST: a write failed; later blocks are dropped until one begins a run. */
typedef void (*wv_rewind_fn)(void* user, int32_t kind, int32_t request, int32_t value);
enum { WV_REWIND_OPENED = 1, WV_REWIND_WEEK = 2, WV_REWIND_DONE = 3, WV_REWIND_LOST = 4 };
/* Opens the file on a worker; its folder must exist. most: its size in bytes before the oldest go.
 * Answers come from this thread's message loop. Moments are ms since 1970, texts UTF-8. */
WV_API int32_t wv_rewind_open(const uint16_t* file, int64_t most, wv_rewind_fn cb, void* user);
/* Starts a block, what changed at one moment. run: 0, or the id of a run that begins; then every open tab follows. */
WV_API void wv_rewind_begin(int64_t at_ms, int64_t run);
/* A tab as it is from now on. place orders the tabs of a window. */
WV_API int32_t wv_rewind_tab(int32_t tab, int32_t window, int32_t flags, double place, const char* url, int32_t url_len, const char* title, int32_t title_len);
/* The same page as before in another place. */
WV_API void wv_rewind_same(int32_t tab, int32_t window, int32_t flags, double place);
WV_API int32_t wv_rewind_title(int32_t tab, const char* title, int32_t title_len);
WV_API void wv_rewind_gone(int32_t tab);
WV_API void wv_rewind_slept(int64_t from_ms, int64_t to_ms);
/* The PC's clock was set by by_ms, so all of this run lies that much later. The block's moment is by the old clock. */
WV_API void wv_rewind_clock(int64_t by_ms);
/* Hashes of the addresses that tabs show but that are not kept; they replace the last ones. */
WV_API void wv_rewind_marks(const uint64_t* marks, int32_t count);
/* goodnet ends here. */
WV_API void wv_rewind_stop(void);
/* Hands the block to the worker, which writes it at once. An empty one says that goodnet is still running. */
WV_API int32_t wv_rewind_write(void);
/* The hash of an address, never 0. */
WV_API uint64_t wv_rewind_hash(const char* url, int32_t url_len);
/* The hashes the last run left; valid after OPENED. */
WV_API int32_t wv_rewind_marked(uint64_t* out, int32_t capacity);
/* Asks for all that is kept, as of now_ms; WEEK follows. */
WV_API int32_t wv_rewind_read(int32_t request, int64_t now_ms);
/* u32 1 (0 unreadable), runs, naps, steps, stays, text bytes; run i64 id, from, until; nap i64 from, until; step i64 moment,
 * tabs; stay i64 from, until, f64 place, i32 tab, window, run, flags, u32 url, length, title, length; the text. */
WV_API int32_t wv_rewind_week(int32_t request, const uint8_t** data, int32_t* length);
/* Waits up to wait_ms for that answer: 1 when wv_rewind_week has it. WEEK is posted all the same. */
WV_API int32_t wv_rewind_wait(int32_t request, int32_t wait_ms);
WV_API void wv_rewind_free(int32_t request);
/* Takes a time out. A page a tab came to in it goes for its whole stay. No copy of the old file is left. */
WV_API int32_t wv_rewind_clear(int32_t request, int64_t from_ms, int64_t to_ms, int64_t now_ms);
/* Takes out every stay at an address. */
WV_API int32_t wv_rewind_forget(int32_t request, const char* url, int32_t url_len);
/* Drops what is before keep_from_ms. */
WV_API int32_t wv_rewind_tidy(int64_t keep_from_ms);
/* Deletes the file. A block that begins a run makes a new one. */
WV_API int32_t wv_rewind_wipe(int32_t request);
/* Writes what waits and ends the worker, waiting up to wait_ms. */
WV_API void wv_rewind_close(int32_t wait_ms);
WV_API int32_t wv_rewind_stats(int64_t* bytes, int32_t* writes, int32_t* rewrites, int32_t* read_us);
#ifdef WVSHIM_TEST
/* While on, every write fails as on a full disk (disk), or a new file is not swapped in (swap). */
WV_API void wv_rewind_test_fail(int32_t disk, int32_t swap);
#endif

/* Checks a CRX3 package of the Chrome Web Store. Any thread. Returns S_OK when the check ran; reason gets the verdict. */
enum { WV_CRX_OK = 0, WV_CRX_NOT_CRX = 1, WV_CRX_CHANGED = 2, WV_CRX_OTHER_EXTENSION = 3, WV_CRX_NOT_SIGNED = 4 };
/* expected_id may be null for any ID. archive_offset: where the zip begins in bytes.
 * id (33 units) and key_base64 (1024 units, the manifest's "key") are filled for WV_CRX_OK only. */
WV_API int32_t wv_crx_verify(const uint8_t* bytes, size_t length, const uint16_t* expected_id, int32_t* reason, uint16_t* id, uint16_t* key_base64, size_t* archive_offset);

/* result of the calls below; status is the HTTP status. They return S_OK when the call ran, E_INVALIDARG for bad arguments.
 * Any thread; no cookies are sent. */
enum { WV_FETCH_OK = 0, WV_FETCH_REFUSED = 1, WV_FETCH_TOO_BIG = 2, WV_FETCH_TIMED_OUT = 3, WV_FETCH_CERTIFICATE = 4,
       WV_FETCH_FAILED = 5, WV_FETCH_CANCELLED = 6, WV_FETCH_FILE = 7, WV_FETCH_RATE_LIMITED = 8 };
/* Downloads a package to staging_file, which must not exist and is removed on failure: at most 100 MB and 60 s, one
 * redirect, to the Store's package host only. cancel and percent may be null and are used between chunks. */
WV_API int32_t wv_crx_fetch(const uint16_t* id, const uint16_t* runtime_version, const uint16_t* staging_file,
                            volatile int32_t* cancel, volatile int32_t* percent, int32_t* result, int32_t* status, uint64_t* bytes);

/* The Store's update check for id at installed_version: one GET, no redirect. out gets the XML, at most 64 KB. */
WV_API int32_t wv_crx_check(const uint16_t* id, const uint16_t* installed_version, const uint16_t* runtime_version,
                            uint8_t* out, size_t capacity, size_t* length, int32_t* result, int32_t* status);

/* Downloads a package from the address of an update answer: https on the Store's package host, no redirect.
 * Other rules as wv_crx_fetch. */
WV_API int32_t wv_crx_fetch_blob(const uint16_t* url, const uint16_t* runtime_version, const uint16_t* staging_file,
                                 volatile int32_t* cancel, int32_t* result, int32_t* status, uint64_t* bytes);

/* The updater's GET of an https address on api.github.com, at most 64 KB. A spent rate limit gives WV_FETCH_RATE_LIMITED. */
WV_API int32_t wv_update_get(const uint16_t* url, uint8_t* out, size_t capacity, size_t* length, int32_t* result,
                             int32_t* status);
/* Downloads a release asset from github.com, by one redirect to GitHub's storage hosts: at most 512 MB and 10 minutes.
 * staging_file and cancel as for wv_crx_fetch. */
WV_API int32_t wv_update_download(const uint16_t* url, const uint16_t* staging_file, volatile int32_t* cancel,
                                  int32_t* result, int32_t* status, uint64_t* bytes);

/* Ed25519 (RFC 8032): public_key 32 bytes, signature 64. 1 when it is valid, 0 otherwise. */
WV_API int32_t wv_ed25519_verify(const uint8_t* public_key, const uint8_t* signature, const uint8_t* message,
                                 size_t length);
#ifdef WVSHIM_TEST
/* Test builds only: signs message with the key of seed (32 bytes) into signature (64 bytes). 1 on success. */
WV_API int32_t wv_test_ed25519_sign(const uint8_t* seed, const uint8_t* message, size_t length, uint8_t* signature);
#endif
#ifdef WVSHIM_TEST
/* Test hook: queues the answer to the next request; no socket is opened. Without a body it is body_length copies of fill.
 * delay_ms runs on the test clock; certificate 1: the engine refuses it. A request without an answer fails. */
WV_API void wv_test_fetch_answer(int32_t status, const uint16_t* location, const uint8_t* body, size_t body_length,
                                 uint8_t fill, int32_t delay_ms, int32_t certificate);
WV_API void wv_test_fetch_reset(void);
WV_API int32_t wv_test_fetch_url_count(void);
/* The URL of request index: its length, -1 for none. */
WV_API int32_t wv_test_fetch_url(int32_t index, uint16_t* out, int32_t capacity);
/* Sets the cancel flag once this many body bytes were handed out; -1 never. */
WV_API void wv_test_fetch_cancel_after(int64_t bytes);
/* Queues a 403 as the API's rate limit gives it. */
WV_API void wv_test_fetch_rate_limited(void);
WV_API int64_t wv_test_fetch_handed(void);
#endif

/* result of wv_sqlite_read. */
enum { WV_SQLRO_OK = 0, WV_SQLRO_MISSING = 1, WV_SQLRO_FAILED = 2, WV_SQLRO_TOO_BIG = 3 };
/* The fixed statements. FAVICON_MAPS: rowid, page address, icon id. BITMAPS: rowid, icon id, width, height, bytes.
 * BLOB: the bitmap of rowid after as hex, at most 32 KB. */
enum { WV_SQLRO_CHROMIUM_COUNTS = 1, WV_SQLRO_CHROMIUM_VISITS = 2, WV_SQLRO_FIREFOX_COUNTS = 3, WV_SQLRO_FIREFOX_VISITS = 4,
       WV_SQLRO_CHROMIUM_VISITS_TYPED = 5, WV_SQLRO_FIREFOX_VISITS_TYPED = 6, WV_SQLRO_FAVICON_MAPS = 7,
       WV_SQLRO_FAVICON_BITMAPS = 8, WV_SQLRO_FAVICON_BLOB = 9 };
/* Reads path read-only by Windows' own SQLite. Any thread; stops after 15 s. after and limit (at most 1000) page the rows.
 * U+001F stands between fields, U+001E ends a row; a text is cut at 1024 units, a blob at 65536. */
WV_API int32_t wv_sqlite_read(const uint16_t* path, int32_t statement, int64_t after, int32_t limit,
                              uint16_t* out, size_t capacity, size_t* length, int32_t* rows, int32_t* result);
#ifdef WVSHIM_TEST
/* Test hook: runs sql on the database at path, making it if needed. wal: its rows stay in the -wal file. */
WV_API int32_t wv_test_sqlite_make(const uint16_t* path, const uint16_t* sql, int32_t wal);
/* Test hook: loads the DLL from dir at the next read; null for the system folder again. */
WV_API void wv_test_sqlite_dll_dir(const uint16_t* dir);
/* Test hook: the path of the loaded DLL and its length, -1 for none. */
WV_API int32_t wv_test_sqlite_loaded_path(uint16_t* out, int32_t capacity);
#endif

/* Registers goodnet as a browser. Keys are relative to HKCU\Software; only goodnet's own can be written,
 * any other gives WV_REG_REFUSED. On the UI thread. */
enum { WV_REG_OK = 0, WV_REG_REFUSED = 1, WV_REG_FAILED = 2, WV_REG_MISSING = 3 };
/* Writes a REG_SZ value; name "" is the key's default value. */
WV_API int32_t wv_reg_set(const uint16_t* key, const uint16_t* name, const uint16_t* data);
/* Removes a key and all under it, or a value. One that is not there is no error. */
WV_API int32_t wv_reg_remove_tree(const uint16_t* key);
WV_API int32_t wv_reg_remove_value(const uint16_t* key, const uint16_t* name);
/* The ProgId the user chose for http or https; WV_REG_MISSING when there is none. Never writes. */
WV_API int32_t wv_reg_user_choice(const uint16_t* scheme, uint16_t* out, size_t capacity, size_t* length);
#ifdef WVSHIM_TEST
/* Test hook: moves all calls above under Software\<name>, which must start with goodnet-test-. */
WV_API int32_t wv_test_registry_root(const uint16_t* name);
/* Test hook: deletes that root and goes back to the real one. Refused without a test root. */
WV_API int32_t wv_test_registry_drop(void);
/* Test hook: writes a value under the test root without the check of the key. */
WV_API int32_t wv_test_registry_write(const uint16_t* key, const uint16_t* name, const uint16_t* data);
/* Test hook: every REG_SZ value under the test root as "key TAB name TAB data LF"; the length, -1 when it does not fit. */
WV_API int32_t wv_test_registry_dump(uint16_t* out, size_t capacity);
#endif

/* Browser extensions of the normal profile; any other environment gets E_INVALIDARG. Answers come from the message loop. */
typedef void (*wv_ext_add_fn)(void* user, const uint16_t* id, int32_t hr);
/* Once per extension with kind 0 (value 1 when enabled), then once with kind 1 and the result as value. */
typedef void (*wv_ext_list_fn)(void* user, int32_t kind, const uint16_t* id, const uint16_t* name, int32_t value);
/* S_OK removed, S_FALSE no extension has that ID. */
typedef void (*wv_ext_remove_fn)(void* user, int32_t hr);
/* Loads an unpacked folder; cb gets the ID WebView2 gives it (32 letters, a to p). */
WV_API int32_t wv_ext_add(wv_env* env, const uint16_t* folder, wv_ext_add_fn cb, void* user);
WV_API int32_t wv_ext_list(wv_env* env, wv_ext_list_fn cb, void* user);
/* E_PENDING while a remove of the same ID has not answered. */
WV_API int32_t wv_ext_remove(wv_env* env, const uint16_t* id, wv_ext_remove_fn cb, void* user);
/* A view for an extension's popup, already on its way to url when cb runs. Only for the normal environment with extensions.
 * Close it with wv_view_close. */
WV_API int32_t wv_ext_popup_view(wv_env* env, void* parent_hwnd, const uint16_t* url, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user);
#ifdef WVSHIM_TEST
/* Test hook: accepts test publisher key 1 or 2 as the Web Store's; 0 the real one again. */
WV_API int32_t wv_test_crx_publisher(int32_t which);
/* Test hook: the public key (SPKI) of developer key 0 to 2 (role 0) or publisher key 1 to 3 (role 1). */
WV_API int32_t wv_test_crx_key_spki(int32_t role, int32_t which, uint8_t* out, size_t capacity, size_t* length);
/* Test hook: a CRX3 of archive, signed by developer key 0 to 2 and publisher key 1 to 3 (0 for none). */
WV_API int32_t wv_test_crx_build(const uint8_t* archive, size_t archive_length, int32_t developer, int32_t publisher, uint8_t* out, size_t capacity, size_t* length);
#endif

/* What a screen reader hears of the frame (uia.cpp). The window gets WV_UI_ASK when its nodes are wanted and must call
 * wv_ui_tree before it returns. WV_UI_ACT: wParam the node's id, lParam 1 press it, 0 focus it. */
#define WV_UI_ASK 0x8051
#define WV_UI_ACT 0x8052
enum { WV_UI_ENABLED = 1, WV_UI_FOCUSABLE = 2, WV_UI_FOCUSED = 4, WV_UI_ON = 8, WV_UI_PRESS = 16, WV_UI_CHOICE = 32, WV_UI_TOGGLE = 64, WV_UI_VALUE = 128 };
/* Answers WM_GETOBJECT; -1 for a question that is not for it. */
WV_API int64_t wv_ui_object(void* hwnd, uint64_t wp, int64_t lp);
/* Records of i32 id (not 0), parent index (-1 none), control type, flags, u64 window, i32 x, y, width, height in its client
 * pixels, then name and value, each i32 length + UTF-16. */
WV_API int32_t wv_ui_tree(void* hwnd, const uint8_t* data, int32_t length);
/* Whether anyone listens. */
WV_API int32_t wv_ui_heard(void* hwnd);
WV_API void wv_ui_focus(void* hwnd, int32_t id);
/* Reads a line out. */
WV_API void wv_ui_say(void* hwnd, const uint16_t* text);
/* Lets go of a window that ends. */
WV_API void wv_ui_gone(void* hwnd);
#ifdef WVSHIM_TEST
/* Test hook: walks the window's nodes as a screen reader does and presses the one named press ("" for none).
 * The text has a line for each: spaces for its depth, control type, name and states. */
WV_API void wv_ui_test_walk(void* hwnd, const uint16_t* press);
WV_API int32_t wv_ui_test_walked(uint16_t* out, int32_t capacity);
/* Test hook: listens to the window from now on. The text is "said <words>" and "focus <name>" lines, -1 until it listens. */
WV_API void wv_ui_test_listen(void* hwnd);
WV_API int32_t wv_ui_test_told(uint16_t* out, int32_t capacity);
#endif

#ifdef __cplusplus
}
#endif

#endif
