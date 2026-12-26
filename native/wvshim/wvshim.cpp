#define WVSHIM_BUILD
#define _CRT_RAND_S
#include "wvshim.h"

#include <stdlib.h>

#include <windows.h>
#include <dwmapi.h>
#include <ole2.h>
#include <wincodec.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include "agent_net.h"
#include "content_pages.h"
#include "env_internal.h"
#include "keep_off.h"
#include "picture.h"
#include "store.h"
#include "top_script.h"
#include "volume_script.h"
#include "names_script.h"
#include "hide_script.h"
#include "news_script.h"
#include "store_button.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

extern "C" IMAGE_DOS_HEADER __ImageBase;

struct NetHold;

// The exit listener of an environment; the handler and the environment share it.
struct ExitHook {
    EventRegistrationToken token{};
    bool active = false;
};

// The normal profile, kept so its data can be cleared with no view open (see wv_env_clear).
struct Origin;

struct ProfileHold {
    ComPtr<ICoreWebView2Environment> env;
    // What the downloads of the hidden view (the retries) are in, and which retry navigated
    // last: a retry's timer only blanks its own page.
    std::shared_ptr<Origin> origin;
    uint32_t nav_gen = 0;
    // False once the environment is released.
    std::shared_ptr<bool> alive;
    ComPtr<ICoreWebView2Profile> profile;
    // The view the profile was taken from, null for the hidden one: every call on it fails once that view has closed.
    wv_view* from = nullptr;
    // A hidden view, made when no view gave a profile that works, or when the last view closes
    // and the browser is to go on (stays). It then goes with the next view there is, unless something
    // else used it meanwhile (for_stay). priv: it is InPrivate, or it is not made.
    ComPtr<ICoreWebView2Controller> controller;
    bool priv = false;
    bool stays = false, for_stay = false;
    HWND parent = nullptr;
    bool making = false;
    // Clears that wait for the hidden view; each is told whether the profile came.
    std::vector<std::function<void(bool)>> waiting;
    EventRegistrationToken download{};
    // What the engine keeps of what the user types into forms (wv_env_fill).
    bool passwords = false, forms = false;
};

struct wv_env {
    ComPtr<ICoreWebView2Environment> env;
    std::shared_ptr<ProfileHold> hold = std::make_shared<ProfileHold>();
    std::shared_ptr<ExitHook> hook = std::make_shared<ExitHook>();
    // An agent's environment: its views are made InPrivate, so cookies and the like stay in
    // memory and less reaches the disk.
    bool agent = false;
    // A private environment: every view is InPrivate or is not made, and a crash report
    // the engine writes in its folder is deleted.
    bool priv = false;
    bool extensions = false;
    // The way out of an agent's browser; null for any other environment.
    std::shared_ptr<NetHold> net;
    std::wstring folder;
    // False once the environment is released: an answer in flight is dropped.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

// A new-window request held by its deferral until the host answers it.
struct HeldWindow {
    ComPtr<ICoreWebView2NewWindowRequestedEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
    wv_new_window info{};
};

// A script dialog held by its deferral until the host answers it. Kind: 0 alert,
// 1 confirm, 2 prompt, 3 leave (beforeunload).
struct HeldDialog {
    ComPtr<ICoreWebView2ScriptDialogOpeningEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
    int32_t kind = 0;
    std::wstring uri;
    std::wstring default_text;
};

struct FrameHook;

// A permission request the host answers; the page waits until it does. frame is the frame whose
// document asked, null for the page's own.
// args and deferral are null for a question of goodnet's own (more_downloads).
struct HeldPermission {
    ComPtr<ICoreWebView2PermissionRequestedEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
    COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
    FrameHook* frame = nullptr;
};

// A download that waits for the user's say about more of them (see more_downloads).
struct HeldDownload {
    ComPtr<ICoreWebView2DownloadStartingEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
};

// A context menu the host answers: the page waits until wv_context_menu_answer completes the request.
struct HeldMenu {
    ComPtr<ICoreWebView2ContextMenuRequestedEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
};

// A frame of the page, watched for its navigation and its end (see frame_navigating).
struct FrameHook {
    ComPtr<ICoreWebView2Frame> frame;
    EventRegistrationToken nav{}, destroyed{}, child{}, message{}, content{}, permission{};
    bool has_nav = false, has_destroyed = false, has_child = false, has_message = false, has_content = false, has_permission = false;
    // The frame's document has a picture in picture out, as its script said; whether it is a video's.
    bool pip = false;
    // What goes on in it that ends (BUSY_ENDS).
    int32_t live = 0;
    bool picture = false;
    // Its size and the colour at its top edge (0xRRGGBBAA), as its script said (top_reported).
    int top_w = 0, top_h = 0;
    uint32_t top = 0;
    // Its number in what is told of the fields for a name (WV_EVENT_NAMES), 0 as long as it told nothing.
    int32_t names_id = 0;
};

// What a download's file is in: the controller of the view it started in. A view that is
// closed while a download of it goes on is kept (parked) until the download ends, since the
// engine stops a download whose controller is closed.
struct Origin {
    ComPtr<ICoreWebView2Controller> controller;
    // False once the environment is released.
    std::shared_ptr<bool> env_alive;
    // The downloads of this origin that go on (in progress, paused, or interrupted but able to
    // resume).
    int32_t live = 0;
    bool parked = false;
    std::vector<HeldDialog> orphans;
};

enum { DL_IN_PROGRESS = 0, DL_PAUSED = 1, DL_INTERRUPTED = 2, DL_COMPLETE = 3, DL_CANCELLED = 4, DL_FAILED = 5 };

// A download goodnet follows from DownloadStarting until it ends (see dl_update). It belongs
// to goodnet, not to the view that started it.
struct DlRec {
    int32_t handle = 0;
    ComPtr<ICoreWebView2DownloadOperation> op;
    // The page it started in, for the browser's own download window.
    ComPtr<ICoreWebView2> web;
    EventRegistrationToken state_token{}, bytes_token{};
    bool has_state = false, has_bytes = false;
    // The view, while it lives; the origin outlives it.
    wv_view* v = nullptr;
    std::shared_ptr<Origin> origin;
    bool priv = false, agent = false;
    // The view the download started in, or the view that opened it when that was a popup
    // (as a number to compare, never to call through); 0 for the hidden view of a retry.
    uint64_t from_view = 0;
    // The browser's own check (SmartScreen) decides on this file and shows its own window.
    bool held = false;
    // Held at its full size for 2 s: waiting for that check.
    bool review = false;
    bool mark_failed = false;
    // Cancelled because it sat at its full size with nothing to wait for; and a held file whose
    // browser window had no view to show on.
    bool stalled = false, no_view = false, lost = false;
    // Cut off, given up on by the engine, and able to go on: it waits for the user's Resume.
    bool broken = false;
    // The most bytes it had when the engine started it again, and how many starts since came no further: a
    // server that sends the whole file anew each time never gets past the same place.
    int64_t furthest = 0;
    int32_t no_further = 0;
    // Resume was called on an operation the engine had ended: the start it reports next is blind.
    bool same_op = false;
    // The engine goes on with the file and says nothing more about it (see dl_look): its size on the
    // disk tells how far it is.
    bool blind = false;
    bool blind_paused = false;
    int64_t on_disk = 0;
    int32_t still = 0;
    UINT_PTR look_timer = 0;
    // Review was asked while no view the user can see existed: it opens when one does.
    bool review_wanted = false;
    bool live = false, ended = false;
    int32_t state = DL_IN_PROGRESS;
    // The name the file has until it is whole, which is where the engine writes it; empty once it has its own (path).
    std::wstring part;
    // The user chose a file that is there already: the new one takes its place once it is whole.
    bool replace = false;
    // Whole since then (GetTickCount64), and still without its own name (see dl_name).
    ULONGLONG whole_at = 0;
    UINT_PTR name_timer = 0;
    // Windows refused the name to the end: the file keeps the other one. Or: it is beside the file it was to replace.
    bool kept = false, beside = false;
    // Why the engine stopped, as it numbers its reasons.
    int32_t why = 0;
    std::wstring url, referrer, path, mime;
    int64_t start_ms = 0, end_ms = 0, total = 0, received = 0;
    ULONGLONG sent_at = 0;
    UINT_PTR review_timer = 0;
    UINT_PTR lost_timer = 0;
};

// A DevTools call waiting for its answer (see wv_devtools_call).
struct DevCall {
    bool open = true;
    UINT_PTR timer = 0;
};

// What a DevTools call or event delivered: the JSON as UTF-8, held until the host takes it.
struct DevResult {
    std::string json;
    int32_t hr = 0;
};

// A flattened child session the engine attached (a cross-site frame).
struct DevSession {
    std::wstring id, target, type, url, parent;
};

// An event handler on a DevTools event name.
struct DevSub {
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> receiver;
    EventRegistrationToken token{};
};

// A script of goodnet's that stands in a world of its own in a document (page_worlds): the world there, "" for none, and the calls
// that wait for it. turn counts the times it was taken out.
struct ScriptWorld {
    const int kind;
    std::wstring id;
    bool joining = false;
    int turn = 0;
    std::vector<std::pair<int32_t, std::wstring>> calls;
};

struct wv_view {
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    // The folder of a private environment's crash reports; empty for any other view.
    std::wstring crash_dir;
    wv_event_fn events = nullptr;
    void* events_user = nullptr;
    EventRegistrationToken source{}, title{}, nav_start{}, nav_done{}, download{}, history{}, content{};
    // The id of the navigation that started last, as NAV_START sent it, and the address it asks
    // for (its latest redirect's, see nav_address) until it commits or becomes a download.
    int32_t last_nav = 0;
    std::wstring nav_url;
    EventRegistrationToken accelerator{}, got_focus{}, lost_focus{}, move_focus{}, zoom{};
    std::vector<int32_t> keys;
    // Alt went down with nothing else held, and no other key has gone down since.
    bool alt_alone = false;
    EventRegistrationToken new_window{}, close_requested{}, message{}, cert_error{};
    // The hold of goodnet's own user gesture (wv_devtools_call, GESTURE_HOLD_MS): until this time
    // (GetTickCount64, ms) the view's new windows are refused and its fullscreen is left. A press
    // of the user's own in the page ends it (busy_reported, 'g').
    ULONGLONG gesture_until = 0;
    // The presses an agent sent (wv_devtools_call) that the page has not told of yet, and when the
    // last was sent: a press the page tells of beyond those is the user's own. tell_press: the host
    // waits for the next of those (wv_view_tell_press).
    int32_t agent_presses = 0;
    ULONGLONG agent_press_at = 0;
    bool tell_press = false;
    // The last press the page told of was an agent's.
    bool agent_pressed = false;
    // The fields for a name (names_script.h): whether the script of the pages has that part, whether the host hears of them, the
    // number the last frame got, whether goodnet's list is up (1) with a row lit (2) and for which frame, and the key that was taken for it and is down.
    bool names = false, names_on = false;
    int32_t names_frames = 0, names_list = 0, names_frame = 0;
    UINT names_down = 0;
    // goodnet's button on the Chrome Web Store (store_button.h): whether the host asked for it, whether the next documents
    // get its script and that script's id, what it says (JSON), and the script's world in the document shown (its DevTools
    // context, "" for none) with a count that ends what an older document still answers.
    bool store_wanted = false, store_on = false;
    std::wstring store_script_id, store_face, store_world;
    int store_doc = 0;
    EventRegistrationToken full_screen{};
    std::map<int32_t, HeldWindow> windows;
    int32_t last_window = 0;
    EventRegistrationToken script_dialog{}, failed{};
    std::map<int32_t, HeldDialog> dialogs;
    int32_t last_dialog = 0;
    std::map<int32_t, HeldPermission> permissions;
    int32_t last_permission = 0;
    // The frame a permission request comes from, told by the frame's own event just before the
    // view's (see hook_frame); null for the page itself.
    FrameHook* asking_frame = nullptr;
    EventRegistrationToken context_menu{};
    bool has_context_menu = false;
    std::map<int32_t, HeldMenu> menus;
    int32_t last_menu = 0;
    // The dialogs of documents that are gone (a frame that ended, a page a commit replaced):
    // never completed while the view lives, since completing one after its document is gone
    // ends the browser process. They are answered once the view is closed.
    std::vector<HeldDialog> orphans;
    EventRegistrationToken frame_created{};
    bool has_frame_created = false;
    std::vector<std::shared_ptr<FrameHook>> frames;
    // A navigation started and its new document has not loaded: dialogs of the old page
    // are cancelled at once (see dialog_opening). Cleared at ContentLoading,
    // NavigationCompleted or the download it became; never by a timer, since a held dialog answered
    // after the commit would end the browser process.
    bool nav_open = false;
    // wv_view_ask_leave is waiting to see whether the page lets go.
    bool probing = false;
    // The cancelled probe's navigation: its NavigationCompleted is not reported.
    UINT64 probe_nav = 0;
    // The user chose to stay on the page (wv_view_kept) and has done nothing since: the page's
    // next tries to leave by itself fail without a question. Ends with a press in the page
    // (busy_reported, 'g'), a navigation of goodnet's own, and the page.
    bool kept = false;
    // The page's last trusted click, as its script reported it; click_at 0 before any.
    ULONGLONG click_at = 0;
    bool click_background = false;
    bool click_shift = false;
    // A random token the click-report script carries out of the page's reach; a
    // report without it is the page's own message.
    std::wstring nonce;
    // What the host calls busy_script by in a document, to say something to it: a name of the global scope that is no property of
    // the window, so that the page can neither find it nor put something in its place. A message of chrome.webview it would
    // overhear: the engine makes the event of one with the page's own Event.
    std::wstring ear;
    // The colour set for where the page paints nothing (wv_view_set_background), and whether the
    // document shown has text there (paper_script).
    uint32_t base = 0xFF000000;
    bool paper = false;
    // The colour at the page's top edge (wv_watch_top): whether the view may tell it and does, the script's token and its
    // id, the last colour told of the document shown (0xRRGGBBAA), whether there is one, and the size of the frame it
    // stands in for (0 for none).
    bool top_ok = false, top_on = false, top_told = false;
    std::wstring top_nonce, top_script_id;
    uint32_t top = 0;
    int top_w = 0, top_h = 0;
    // What the host was told last, and what the screen shows instead of the script's word until it does so twice (0xRRGGBB;
    // NO_COLOUR for none). Whether the script's word only stands in for a picture (top_script.h, c) and was not told yet;
    // whether a video plays; the timer of the next look at the screen, and when the last one was.
    static constexpr uint32_t NO_COLOUR = 0xFFFFFFFF;
    uint32_t top_sent = NO_COLOUR, top_doubt = NO_COLOUR, top_word = NO_COLOUR;
    // top_picture: the word is one of a picture, told or not.
    bool top_guess = false, top_video = false, top_picture = false;
    UINT_PTR top_timer = 0;
    ULONGLONG top_looked = 0;
    // A look is under way on its thread. What it brings counts only while top_turn is what it was: no other page, no new word of
    // the script, no full screen since.
    bool top_looking = false;
    int top_turn = 0;
    // No look before then: something of the page was in full screen, and the page is not back on the screen yet.
    ULONGLONG top_rest = 0;
    // The looks still to come after the last change (TOP_LATE_MS).
    int top_more = 0;
    // The key script's own token: a letter of that script is only accepted with it, so a
    // token that leaked from one script says nothing for the others.
    std::wstring key_nonce;
    // Ctrl+K pressed in the page: its id, whether the page's one letter (key_script) is still
    // awaited, when the press was seen (QueryPerformanceCounter), how long the last verdict
    // took in microseconds, and the verdicts seen in the current second. The letter names no
    // press: it answers the one that is pending when it arrives (see key_reported). Fail
    // open: where no letter can come (a frame with no script, a viewer, a page that is
    // busy or gone) the host opens the bar at its deadline. A focused frame of another site
    // answers for the page, by design: it is the one that had the key.
    int32_t key_press = 0;
    bool key_pending = false;
    // It was Ctrl+S, for which a page that saves may take longer (SAVE_WAIT_MS).
    bool key_save = false;
    LONGLONG key_press_at = 0;
    int64_t key_us = 0;
    ULONGLONG key_second = 0;
    int32_t key_count = 0;
    // The id of the key script as the engine knows it, so that it can be taken off and put back
    // behind another script (add_top), or by a test (wv_view_test_key).
    std::wstring key_script_id;
    // The host's own script for the documents of the view (wv_view_watch): whether it is wanted, whether it stands before
    // the key script, and its id.
    bool watch_on = false, watch_early = false;
    std::wstring watch_script_id;
#ifdef WVSHIM_TEST
    // The key events the engine raised, for a test to read (wv_view_test_keys_seen).
    std::vector<int32_t> keys_seen;
#endif
    // What the page's device report script has seen of the document (BUSY_* bits), and
    // the downloads going on, which outlive the document.
    int32_t busy_bits = 0;
    // The top document's part of the bits that end (FrameHook::live has a frame's).
    int32_t live_top = 0;
    int32_t downloads = 0;
    // A picture in picture the top document asked for with a click: when its script said so
    // (0 for none), whether that request is still unanswered, the engine windows of browser
    // process pip_before_pid then open, the about:blank requests that came since (only the
    // first is let through as the picture's; a second makes it unclear which one is), and
    // whether one was let through. pip_windows are the windows it opened for the view (of
    // browser process pip_pid). pip_top: the top document has a picture out (a frame's
    // document says so on its FrameHook).
    ULONGLONG pip_armed_at = 0;
    bool pip_before_valid = false;
    std::vector<HWND> pip_before, pip_windows;
    DWORD pip_before_pid = 0, pip_pid = 0;
    int32_t pip_matches = 0;
    bool pip_passed = false;
    bool pip_top = false;
    // A video of the page is in the engine's picture window (only one per browser process can be), and when the last one
    // left it (0 for never): see pictures.
    bool picture_out = false;
    ULONGLONG picture_left_at = 0;
    // Tests only: this process stands in for the view's browser process.
    DWORD pip_test_pid = 0;
    std::vector<std::shared_ptr<DlRec>> download_ops;
    // The view that opened this one as a popup, as a number (0 when none).
    uint64_t popup_of = 0;
    // The view's controller as the downloads that outlive the view know it.
    std::shared_ptr<Origin> origin;
    EventRegistrationToken dl_dialog{};
    bool has_dl_dialog = false;
    // Where this view's downloads are saved, without asking and without the browser's own
    // download UI; empty leaves them to the browser's default.
    std::wstring download_dir;
    // The downloads the view's pages started since the user's last click in one of them: that click
    // (click_at), and how many. A page that loads itself again goes on with the count (see more_downloads).
    ULONGLONG auto_gesture = 0;
    int32_t auto_count = 0;
    // The user's say about more of them, asked for once a page. It holds until another document commits.
    enum class AutoSay { None, Asked, Yes, No };
    AutoSay auto_say = AutoSay::None;
    std::vector<HeldDownload> auto_held;
    // The last address read was a long one, and the timer that reads the next (see SourceChanged).
    bool source_long = false;
    UINT_PTR source_timer = 0;
    // When the title was last told, and the timer that tells the next (see tell_title).
    ULONGLONG title_at = 0;
    UINT_PTR title_timer = 0;
    // When the document shown committed.
    ULONGLONG committed_at = 0;
    bool closing = false;
    // The browser process exited: no call into the view works but Close.
    bool dead = false;
    // False once the view is closed; script results arriving later are dropped.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    EventRegistrationToken favicon{};
    bool has_favicon = false;
    EventRegistrationToken audio{};
    bool has_audio = false;
    // The icon request that is waiting, and the pixels of the last answer (size x size).
    int32_t favicon_seq = 0;
    int32_t favicon_size = 0;
    std::vector<uint32_t> favicon_pixels;
    // The same for the icon wv_view_load_icon loads.
    int32_t site_icon_seq = 0;
    int32_t site_icon_size = 0;
    std::vector<uint32_t> site_icon_pixels;
    // Agent mode (wv_view_set_agent_rules): the navigations of the page and its frames are
    // checked here, in the handler, and a refused one is cancelled.
    bool agent_filter = false;
    bool agent_local = false;
    // The proxy its connections go through, the address its page goes to and since when.
    std::shared_ptr<NetHold> net;
    std::wstring agent_nav;
    ULONGLONG agent_nav_at = 0;
    EventRegistrationToken frame_nav_start{};
    bool has_frame_nav_start = false;
    // A permission an agent's page asks for (camera, microphone, location, notifications,
    // reading the clipboard, anything) is denied at once, whatever the page says.
    EventRegistrationToken permission{};
    bool has_permission = false;
    // The cancelled navigation whose end is not reported (one the host never heard of).
    UINT64 refused_nav = 0;
    // The goodnet:// scheme (content_pages.h): the address the host allowed for the next
    // navigation (wv_view_allow_internal), and the address of the top-level navigation it let
    // start (internal_nav, its NavigationId), whose document request is answered for it. The
    // environment answers the requests.
    std::wstring internal_allow, internal_open;
    UINT64 internal_nav = 0;
    // The chrome-extension:// address the host allowed for the next navigation (wv_view_allow_extension).
    // Any other extension page, at the top or in a frame, is cancelled.
    std::wstring extension_allow;
    // The root of an extension's popup (chrome-extension://<id>/, wv_view_set_popup_filter). When it is
    // set, a navigation of the page or of a frame that is not under it is cancelled.
    std::wstring popup_prefix;
    // Whether the page the view shows is a goodnet page: set when a goodnet document is served or
    // its navigation completes, cleared when any navigation starts. A goodnet page's own requests
    // are served by it.
    bool goodnet_committed = false;
    // The token of the latest goodnet:// document (32 hex digits, made when the document is
    // answered, see stamp_token; empty when none could be made).
    std::wstring content_token;
    ComPtr<ICoreWebView2Environment> env;
    // That of its environment; null for an agent's.
    std::shared_ptr<ProfileHold> hold;
    EventRegistrationToken content_request{};
    int32_t content_served = 0, content_refused = 0;
    // DevTools (wv_devtools_*): made on first use, released after it has been idle.
    bool dev_on = false;
    int32_t dev_timeout_ms = 3000;
    int32_t dev_idle_ms = 60000;
    int32_t dev_event_seq = 0;
    UINT_PTR dev_idle_timer = 0;
    std::map<int32_t, std::shared_ptr<DevCall>> dev_pending;
    std::map<int32_t, DevResult> dev_results;
    std::map<std::wstring, DevSub> dev_subs;
    std::map<std::wstring, DevSub> dev_internal;
    std::vector<DevSession> dev_sessions;
    std::string dev_sessions_json;
    // The microseconds the last accessibility tree took to trim (for tests).
    int32_t dev_trim_us = 0;
    // The page's volume (wv_view_set_volume), in percent: of the document shown, of the next ones, and the one their script has
    // (100: they get none), with that script's id and whether one is on its way to the engine. volume_used: the view had
    // another volume once. volume_here: a document shown may have the script.
    int volume = 100, volume_next = 100, volume_script_for = 100;
    std::wstring volume_script_id;
    bool volume_used = false;
    bool volume_adding = false, volume_here = false;
    // Counts: what the documents were asked last, the commits, and the searches of this document for sound the script does not
    // know of (volume_look), with whether one goes on and what it was told of: Web Audio contexts, and the nodes of media elements.
    int volume_turn = 0, volume_doc = 0, volume_looks = 0, volume_contexts = 0;
    std::vector<int> volume_media;
    bool volume_looking = false;
    // The document was searched. Since when it is heard while all the script knows of is silent (0: it is not), how often it was
    // found so, and that this went on for so long that the sound is one that cannot be reached.
    bool volume_looked = false, volume_lost = false;
    ULONGLONG volume_strange = 0;
    int volume_stranger = 0;
    UINT_PTR volume_timer = 0;
    // Muted by the host, and by a volume of 0 %.
    bool muted = false, volume_muted = false;
    // The script was taken from the next documents when a navigation was under way already: its document may have it still.
    bool volume_late = false;
    std::map<std::wstring, DevSub> volume_subs;
    // Tests only: the page counts as one that is heard.
    bool volume_test_heard = false;
    // The parts the user has hidden (wv_view_hide_book): the view's book, the rules its next documents get with the script and the
    // script's id ("" on its way), and the script's world in the document shown. hide_turn counts what was given to the engine.
    int32_t hide_book = 0;
    bool hide_on = false;
    std::wstring hide_text, hide_script_id;
    int hide_turn = 0;
    ScriptWorld hide{0};
    // The address that goes to the engine once it has that script (wv_view_navigate), "" for none.
    std::wstring nav_waits;
    UINT_PTR nav_wait_timer = 0;
    // The world of the script that tells what is new on a marked page (wv_view_news_call).
    ScriptWorld news{1};
    // Counts the documents.
    int world_doc = 0;
};

namespace {

const wchar_t POSTER_CLASS[] = L"wvshim-poster";

// A message-only window per UI thread. Ready callbacks and WV_EVENT_RELEASED are
// posted to it, so they run from the message loop and never inside a wv_ call
// (WebView2 may complete environment creation before its call returns).
thread_local HWND poster = nullptr;
thread_local bool ole_ready = false;
// One-shot timers of the poster window, run from the message loop.
thread_local std::map<UINT_PTR, std::function<void()>> timers;
thread_local UINT_PTR last_timer = 0;

LRESULT CALLBACK poster_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_WV_CALL) {
        std::unique_ptr<std::function<void()>> fn(reinterpret_cast<std::function<void()>*>(lp));
        (*fn)();
        return 0;
    }
    if (msg == WM_TIMER) {
        auto it = timers.find(static_cast<UINT_PTR>(wp));
        if (it == timers.end()) return 0;
        KillTimer(hwnd, wp);
        std::function<void()> fn = std::move(it->second);
        timers.erase(it);
        fn();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

UINT_PTR set_timer(UINT ms, std::function<void()> fn) {
    if (!poster) return 0;
    UINT_PTR id = ++last_timer;
    timers[id] = std::move(fn);
    if (!SetTimer(poster, id, ms, nullptr)) {
        timers.erase(id);
        return 0;
    }
    return id;
}

void kill_timer(UINT_PTR id) {
    if (!id || !poster) return;
    KillTimer(poster, id);
    timers.erase(id);
}

// From any thread, to the message loop whose poster it is. A thread that does work for a window is given the window's: it
// has none itself.
bool post_to(HWND to, std::function<void()> fn) {
    auto p = new std::function<void()>(std::move(fn));
    if (PostMessageW(to, WM_WV_CALL, 0, reinterpret_cast<LPARAM>(p))) return true;
    delete p;
    return false;
}

bool post(std::function<void()> fn) {
    return post_to(poster, std::move(fn));
}

HRESULT thread_setup() {
    if (!ole_ready) {
        HRESULT hr = OleInitialize(nullptr);
        if (FAILED(hr)) return hr;
        ole_ready = true;
    }
    if (!poster) {
        HINSTANCE inst = reinterpret_cast<HINSTANCE>(&__ImageBase);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = poster_proc;
        wc.hInstance = inst;
        wc.lpszClassName = POSTER_CLASS;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        poster = CreateWindowExW(0, POSTER_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr);
        if (!poster) return HRESULT_FROM_WIN32(GetLastError());
    }
    return S_OK;
}

const uint16_t* u16(const wchar_t* s) { return reinterpret_cast<const uint16_t*>(s); }
const wchar_t* wc(const uint16_t* s) { return reinterpret_cast<const wchar_t*>(s); }

void send(wv_view* v, int32_t kind, int32_t value, const wchar_t* text) {
    if (!v->closing) v->events(v->events_user, kind, value, u16(text));
}

// For events WebView2 may raise inside a wv_ call (focus moves inside MoveFocus) or
// while a key is still being handled: they reach the host from the message loop.
void send_later(wv_view* v, int32_t kind, int32_t value) {
    post([v, kind, value] { send(v, kind, value, nullptr); });
}

// Like send_later, with a text; the events of one view then arrive in the order they
// were raised.
bool send_later_text(wv_view* v, int32_t kind, int32_t value, const wchar_t* text) {
    std::wstring copy = text ? text : L"";
    return post([v, kind, value, copy] { send(v, kind, value, copy.c_str()); });
}

// A message longer than CONTENT_MESSAGE_UNITS (in UTF-16 units) is dropped before it is copied.
const size_t CONTENT_MESSAGE_UNITS = 16384;

// A message of a goodnet:// page goes to the host as WV_EVENT_CONTENT_MESSAGE, with its source and
// the navigation's token. Nothing else is forwarded: not a web page's message, and none before the
// page has committed.
void content_reported(wv_view* v, ICoreWebView2WebMessageReceivedEventArgs* args, bool main) {
    if (v->closing || !v->goodnet_committed || v->content_token.empty()) return;
    LPWSTR source = nullptr, s = nullptr;
    if (SUCCEEDED(args->get_Source(&source)) && source && SUCCEEDED(args->TryGetWebMessageAsString(&s)) && s && wcslen(s) <= CONTENT_MESSAGE_UNITS) {
        std::wstring text = std::wstring(source) + L"\n" + v->content_token + L"\n" + s;
        send_later_text(v, WV_EVENT_CONTENT_MESSAGE, main ? 1 : 0, text.c_str());
    }
    CoTaskMemFree(source);
    CoTaskMemFree(s);
}

void remove_frame_handlers(wv_view* v) {
    if (v->has_frame_created) {
        ComPtr<ICoreWebView2_4> web4;
        if (SUCCEEDED(v->web.As(&web4))) web4->remove_FrameCreated(v->frame_created);
        v->has_frame_created = false;
    }
    for (auto& h : v->frames) {
        if (h->has_nav) {
            ComPtr<ICoreWebView2Frame2> frame2;
            if (SUCCEEDED(h->frame.As(&frame2))) frame2->remove_NavigationStarting(h->nav);
        }
        if (h->has_message) {
            ComPtr<ICoreWebView2Frame2> frame2;
            if (SUCCEEDED(h->frame.As(&frame2))) frame2->remove_WebMessageReceived(h->message);
        }
        if (h->has_content) {
            ComPtr<ICoreWebView2Frame2> frame2;
            if (SUCCEEDED(h->frame.As(&frame2))) frame2->remove_ContentLoading(h->content);
        }
        if (h->has_permission) {
            ComPtr<ICoreWebView2Frame3> frame3;
            if (SUCCEEDED(h->frame.As(&frame3))) frame3->remove_PermissionRequested(h->permission);
        }
        if (h->has_destroyed) h->frame->remove_Destroyed(h->destroyed);
        if (h->has_child) {
            ComPtr<ICoreWebView2Frame7> frame7;
            if (SUCCEEDED(h->frame.As(&frame7))) frame7->remove_FrameCreated(h->child);
        }
    }
    v->frames.clear();
}

// A download that waits for the host to say where it is saved (wv_downloads_set_ask). Its
// DownloadStarting event is deferred until wv_download_answer; the view may close meanwhile, and
// then the download goes on as one started with no view.
struct AskRec {
    int32_t id = 0;
    ComPtr<ICoreWebView2DownloadStartingEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
    ComPtr<ICoreWebView2> web;
    wv_view* v = nullptr;
    std::shared_ptr<Origin> hidden;
    // Read when the download was asked, so a window that closed meanwhile is not read again.
    bool priv = false;
    // Not started by a click of the user: its origin is asked once a minute (see auto_asks).
    bool automatic = false;
    std::wstring origin;
    std::wstring name;
    // The window the dialog opens over (its HWND); 0 for none.
    int64_t owner = 0;
    // Automatic downloads from the same origin that wait for this ask's answer.
    std::vector<int32_t> followers;
};
std::map<int32_t, std::shared_ptr<AskRec>> download_asks;
int32_t last_ask = 0;

// The last ask an origin's automatic download made: while it is within ASK_EVERY_MS, the origin's
// automatic downloads follow its answer (the folder it was saved to) instead of asking again.
struct AutoAsk {
    int64_t at = 0;
    int32_t leader = 0;
    bool answered = false;
    bool cancelled = false;
    std::wstring folder;
};
std::map<std::wstring, AutoAsk> auto_asks;
const int64_t ASK_EVERY_MS = 60000;
// A download whose view had a click this recently was started by the user.
const ULONGLONG USER_DOWNLOAD_MS = 5000;

// The view lets go of its downloads, which go on without it.
void remove_download_handlers(wv_view* v) {
    for (auto& d : v->download_ops) d->v = nullptr;
    for (auto& kv : download_asks) {
        if (kv.second->v == v) kv.second->v = nullptr;
    }
    v->download_ops.clear();
    v->downloads = 0;
    if (v->has_dl_dialog) {
        ComPtr<ICoreWebView2_9> web9;
        if (SUCCEEDED(v->web.As(&web9))) web9->remove_IsDefaultDownloadDialogOpenChanged(v->dl_dialog);
        v->has_dl_dialog = false;
    }
}

void dev_release(wv_view* v);

void remove_handlers(wv_view* v) {
    remove_frame_handlers(v);
    remove_download_handlers(v);
    v->web->remove_SourceChanged(v->source);
    v->web->remove_DocumentTitleChanged(v->title);
    v->web->remove_NavigationStarting(v->nav_start);
    if (v->has_frame_nav_start) {
        v->web->remove_FrameNavigationStarting(v->frame_nav_start);
        v->has_frame_nav_start = false;
    }
    if (v->has_permission) {
        v->web->remove_PermissionRequested(v->permission);
        v->has_permission = false;
    }
    dev_release(v);
    v->web->remove_NavigationCompleted(v->nav_done);
    v->web->remove_ContentLoading(v->content);
    ComPtr<ICoreWebView2_4> web4;
    if (SUCCEEDED(v->web.As(&web4))) web4->remove_DownloadStarting(v->download);
    ComPtr<ICoreWebView2_14> web14;
    if (SUCCEEDED(v->web.As(&web14))) web14->remove_ServerCertificateErrorDetected(v->cert_error);
    v->web->remove_HistoryChanged(v->history);
    v->controller->remove_AcceleratorKeyPressed(v->accelerator);
    v->controller->remove_GotFocus(v->got_focus);
    v->controller->remove_LostFocus(v->lost_focus);
    v->controller->remove_MoveFocusRequested(v->move_focus);
    v->controller->remove_ZoomFactorChanged(v->zoom);
    v->web->remove_NewWindowRequested(v->new_window);
    // The page may still ask for one until it is gone, and closing can wait (close_view, park_view). A request nobody hears gets a
    // window of the engine's own, which no one closes.
    EventRegistrationToken last{};
    v->web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                args->put_Handled(TRUE);
                return S_OK;
            }).Get(),
        &last);
    if (v->has_context_menu) {
        ComPtr<ICoreWebView2_11> web11;
        if (SUCCEEDED(v->web.As(&web11))) web11->remove_ContextMenuRequested(v->context_menu);
        v->has_context_menu = false;
    }
    v->web->remove_ContainsFullScreenElementChanged(v->full_screen);
    v->web->remove_WindowCloseRequested(v->close_requested);
    v->web->remove_WebMessageReceived(v->message);
    v->web->remove_WebResourceRequested(v->content_request);
    v->web->remove_ScriptDialogOpening(v->script_dialog);
    v->web->remove_ProcessFailed(v->failed);
    if (v->has_favicon) {
        ComPtr<ICoreWebView2_15> web15;
        if (SUCCEEDED(v->web.As(&web15))) web15->remove_FaviconChanged(v->favicon);
        v->has_favicon = false;
    }
    if (v->has_audio) {
        ComPtr<ICoreWebView2_8> web8;
        if (SUCCEEDED(v->web.As(&web8))) web8->remove_IsDocumentPlayingAudioChanged(v->audio);
        v->has_audio = false;
    }
}

// Answers a held request with no window: the opener gets null.
void block_window(HeldWindow& w) {
    w.args->put_Handled(TRUE);
    w.deferral->Complete();
}

// Answers every request the view still holds with no window. Completing one after its
// page navigated away would end the browser process.
void block_windows(wv_view* v) {
    for (auto& held : v->windows) block_window(held.second);
    v->windows.clear();
}

// Answers every dialog the view still holds as a cancel. Completing one after its page
// navigated to a new document would end the browser process, so this runs
// inside NavigationStarting, before the new document commits.
void cancel_dialogs(wv_view* v) {
    for (auto& held : v->dialogs) held.second.deferral->Complete();
    v->dialogs.clear();
}

// Keeps the dialogs a commit left behind: their page is gone, so they are not completed (see
// orphans), and the host's cards go.
void orphan_dialogs(wv_view* v) {
    for (auto& held : v->dialogs) {
        v->orphans.push_back(held.second);
        send_later(v, WV_EVENT_DIALOG_GONE, held.first);
    }
    v->dialogs.clear();
}

// An address longer than this is read at most every LONG_SOURCE_MS while the page changes it.
const size_t LONG_SOURCE = 8192;
const UINT LONG_SOURCE_MS = 500;

// Tells the host the address of the page: kind 1 in the same document, 0 in a new one.
void tell_source(wv_view* v, int32_t kind) {
    LPWSTR s = nullptr;
    HRESULT hr = v->web->get_Source(&s);
    v->source_long = SUCCEEDED(hr) && s && wcslen(s) > LONG_SOURCE;
    send_later_text(v, WV_EVENT_SOURCE, kind, SUCCEEDED(hr) ? s : nullptr);
    CoTaskMemFree(s);
}

// A page's title is told at most this often: one that changes it without end would keep the window busy with it.
const ULONGLONG TITLE_MS = 100;

void tell_title(wv_view* v) {
    LPWSTR s = nullptr;
    HRESULT hr = v->web->get_DocumentTitle(&s);
    v->title_at = GetTickCount64();
    send_later_text(v, WV_EVENT_TITLE, 0, SUCCEEDED(hr) ? s : nullptr);
    CoTaskMemFree(s);
}

// Denies a request nobody answered. The answer is not kept, so the site may ask again.
void deny_unasked(ICoreWebView2PermissionRequestedEventArgs* args) {
    ComPtr<ICoreWebView2PermissionRequestedEventArgs3> args3;
    if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3)))) args3->put_SavesInProfile(FALSE);
    args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
}

// Holds a permission request for the host's card. The page waits for the answer, so a request
// the host cannot take (the view is closing, or the event cannot be sent) is denied here, as is
// one made while a navigation is open: the document it belongs to is on its way out.
void hold_permission(wv_view* v, ICoreWebView2PermissionRequestedEventArgs* args, COREWEBVIEW2_PERMISSION_KIND kind,
                     FrameHook* frame) {
    ComPtr<ICoreWebView2Deferral> deferral;
    LPWSTR uri = nullptr;
    bool held = !v->closing && !v->nav_open && SUCCEEDED(args->GetDeferral(&deferral)) && SUCCEEDED(args->get_Uri(&uri)) && uri;
    if (held) {
        int32_t id = ++v->last_permission;
        HeldPermission h;
        h.args = args;
        h.deferral = deferral;
        h.kind = kind;
        h.frame = frame;
        v->permissions.emplace(id, h);
        if (send_later_text(v, WV_EVENT_PERMISSION, id, uri)) {
            CoTaskMemFree(uri);
            return;
        }
        v->permissions.erase(id);
    }
    CoTaskMemFree(uri);
    deny_unasked(args);
    if (deferral) deferral->Complete();
}

// Refuses the downloads that wait for a say (see more_downloads).
void cancel_held_downloads(wv_view* v) {
    std::vector<HeldDownload> held;
    held.swap(v->auto_held);
    for (auto& h : held) {
        h.args->put_Cancel(TRUE);
        h.deferral->Complete();
    }
}

// Denies every held permission request of the view and completes it. Runs when a navigation
// starts, when one commits, when the page's process is gone and before the view closes, so no
// card outlives the page that asked.
void cancel_permissions(wv_view* v) {
    if (v->auto_say == wv_view::AutoSay::Asked) v->auto_say = wv_view::AutoSay::No;
    for (auto& held : v->permissions) {
        if (!held.second.args) continue;
        deny_unasked(held.second.args.Get());
        held.second.deferral->Complete();
    }
    v->permissions.clear();
    cancel_held_downloads(v);
}

// Denies the held requests of a frame whose document is gone (of every frame for null) and
// tells the host, whose card goes. The page's own requests stay.
void cancel_frame_permissions(wv_view* v, FrameHook* frame) {
    for (auto it = v->permissions.begin(); it != v->permissions.end();) {
        if (!it->second.frame || (frame && it->second.frame != frame)) {
            ++it;
            continue;
        }
        deny_unasked(it->second.args.Get());
        it->second.deferral->Complete();
        send_later(v, WV_EVENT_PERMISSION_GONE, it->first);
        it = v->permissions.erase(it);
    }
}

// Closes every context menu the view still holds without a command: WebView2 shows nothing and runs nothing.
void cancel_menus(wv_view* v) {
    for (auto& held : v->menus) {
        held.second.args->put_Handled(TRUE);
        held.second.deferral->Complete();
    }
    v->menus.clear();
}

std::wstring without_fragment(const std::wstring& url) {
    size_t i = url.find(L'#');
    return i == std::wstring::npos ? url : url.substr(0, i);
}

// The held dialogs that a frame other than the page's own raised, judged by the URL they
// report; a leave check is the page's.
std::vector<int32_t> frame_dialogs(wv_view* v) {
    LPWSTR s = nullptr;
    std::wstring top;
    if (SUCCEEDED(v->web->get_Source(&s)) && s) top = without_fragment(s);
    CoTaskMemFree(s);
    std::vector<int32_t> ids;
    for (auto& held : v->dialogs) {
        if (held.second.kind != 3 && without_fragment(held.second.uri) != top) ids.push_back(held.first);
    }
    return ids;
}

// A frame starts a navigation: what the frames hold is answered as a cancel inside the
// handler, before the new document commits (a later answer ends the browser process;
// a frame replaced by about:blank commits at once). Held new-window requests
// of a frame are safe either way: completing them after the frame navigated,
// went cross-site or was removed, and the browser lived.
void frame_navigating(wv_view* v) {
    for (int32_t id : frame_dialogs(v)) {
        v->dialogs[id].deferral->Complete();
        v->dialogs.erase(id);
        send_later(v, WV_EVENT_DIALOG_GONE, id);
    }
}

// A frame is gone with dialogs held: they cannot be completed, in the handler or later
// so they are kept unanswered until the view closes.
void frame_gone(wv_view* v) {
    for (int32_t id : frame_dialogs(v)) {
        v->orphans.push_back(v->dialogs[id]);
        v->dialogs.erase(id);
        send_later(v, WV_EVENT_DIALOG_GONE, id);
    }
}

// What the page's device script tells (busy_script), as bits of the BUSY event; the last
// one is for downloads, which the shim sees itself.
const int32_t BUSY_HID = 1, BUSY_USB = 2, BUSY_SERIAL = 4, BUSY_BLUETOOTH = 8, BUSY_MEDIA = 16,
              BUSY_RTC = 32, BUSY_EDITED = 64, BUSY_DOWNLOAD = 128, BUSY_PIP = 256, BUSY_FRAME_EDITED = 512, BUSY_FILES = 1024,
              BUSY_CAMERA = 2048, BUSY_MICROPHONE = 4096;
// What ends while the document stays.
const int32_t BUSY_ENDS = BUSY_MEDIA | BUSY_RTC | BUSY_CAMERA | BUSY_MICROPHONE;
const wchar_t BUSY_PREFIX[] = L"goodnet-busy:";
// What the host says to the script of a document that uses them (ear_call).
const wchar_t STOP_CAMERA[] = L"camera";
const wchar_t STOP_MICROPHONE[] = L"microphone";

void send_busy(wv_view* v) {
    send_later(v, WV_EVENT_BUSY, v->busy_bits | (v->downloads > 0 ? BUSY_DOWNLOAD : 0));
}

// The browser process of the view, 0 for none; a test's own process when it stands in.
DWORD engine_pid(wv_view* v) {
    if (v->pip_test_pid) return v->pip_test_pid;
    UINT32 pid = 0;
    if (!v->web || FAILED(v->web->get_BrowserProcessId(&pid))) return 0;
    return pid;
}

// The visible top-level windows of browser process pid that are the engine's own (a
// picture in picture window is one); none for pid 0.
std::vector<HWND> engine_windows(DWORD pid) {
    struct Scan {
        DWORD pid;
        std::vector<HWND> found;
    } scan{};
    if (pid == 0) return scan.found;
    scan.pid = pid;
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        Scan* s = reinterpret_cast<Scan*>(p);
        DWORD owner = 0;
        GetWindowThreadProcessId(w, &owner);
        wchar_t cls[32] = {};
        if (owner == s->pid && IsWindowVisible(w) && !GetParent(w) && GetClassNameW(w, cls, 32) > 0 &&
            wcscmp(cls, L"Chrome_WidgetWin_1") == 0) {
            s->found.push_back(w);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&scan));
    return scan.found;
}

// How long after its script said the page asked for a picture in picture window the
// request for that window is taken as the picture's.
const ULONGLONG PIP_ARM_MS = 3000;
// A window let through that turned out not to be the picture's may appear after the answer:
// it is looked for again this long after it.
const UINT PIP_LOOK_AGAIN_MS[] = {300, 1500};

// The windows views have taken as their pictures; one is never taken for two views.
std::vector<HWND> pip_claimed;
// The views with a request let through as a picture's and not answered yet.
std::vector<wv_view*> pip_waiting;
#ifdef WVSHIM_TEST
// Tests only: the windows made to stand in for the engine's (wv_view_test_pip).
std::vector<HWND> pip_stand_ins;
#endif

bool pip_claimed_by_any(HWND w) {
    return std::find(pip_claimed.begin(), pip_claimed.end(), w) != pip_claimed.end();
}

// Whether w may still be the picture of a request let through and not answered yet: a
// window of that view's browser process that was not there when its page asked.
bool pip_awaited(HWND w, DWORD pid) {
    for (wv_view* o : pip_waiting) {
        if (o->pip_before_pid == pid && std::find(o->pip_before.begin(), o->pip_before.end(), w) == o->pip_before.end()) return true;
    }
    return false;
}

void pip_unwait(wv_view* v) {
    pip_waiting.erase(std::remove(pip_waiting.begin(), pip_waiting.end(), v), pip_waiting.end());
}

// Whether w is a window of the engine's process pid that could be a picture: it is there,
// is the engine's own class, and is not the developer tools'.
bool pip_window_fits(HWND w, DWORD pid) {
    DWORD owner = 0;
    wchar_t cls[32] = {}, title[16] = {};
    if (!IsWindow(w)) return false;
    GetWindowThreadProcessId(w, &owner);
    if (owner != pid || GetClassNameW(w, cls, 32) <= 0 || wcscmp(cls, L"Chrome_WidgetWin_1") != 0) return false;
    GetWindowTextW(w, title, 16);
    return wcsncmp(title, L"DevTools", 8) != 0;
}

// Lets go of the view's picture windows without closing them.
void pip_forget(wv_view* v) {
    for (HWND w : v->pip_windows) pip_claimed.erase(std::remove(pip_claimed.begin(), pip_claimed.end(), w), pip_claimed.end());
    v->pip_windows.clear();
}

// Closes the engine windows of process pid that appeared since `before` and that no view
// has taken or may still take as its picture: a window was let through as a picture's that
// was not one (a page's own about:blank window), with no frame and outside every limit. A
// window kept on top is a video's picture, which never goes through a request.
void pip_close_strays(const std::vector<HWND>& before, DWORD pid) {
    for (HWND w : engine_windows(pid)) {
        if (std::find(before.begin(), before.end(), w) != before.end() || pip_claimed_by_any(w) || pip_awaited(w, pid) ||
            !pip_window_fits(w, pid) || (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
            continue;
        }
        PostMessageW(w, WM_CLOSE, 0, 0);
    }
}

// The same now and again a little later, for a window that appears after the answer. The
// later looks hold no view: they also run after the view is closed.
void pip_close_strays_soon(const std::vector<HWND>& before, DWORD pid) {
    if (pid == 0) return;
    pip_close_strays(before, pid);
    for (UINT ms : PIP_LOOK_AGAIN_MS) set_timer(ms, [before, pid] { pip_close_strays(before, pid); });
}

// The page's request for the picture in picture window was answered: opened, or refused. The
// request no longer counts. When it opened and one window was let through as the picture's,
// the engine windows that appeared since the page's script asked, and that no view has
// taken, are the picture's, so that closing the view can close them. When it was refused,
// or two windows could have been the picture's, a window let through is not taken as one
// and is closed.
void pip_settled(wv_view* v, bool opened) {
    v->pip_armed_at = 0;
    if (!v->pip_before_valid) return;
    v->pip_before_valid = false;
    pip_unwait(v);
    std::vector<HWND> before = std::move(v->pip_before);
    v->pip_before.clear();
    bool passed = v->pip_passed, clear = v->pip_matches <= 1;
    DWORD pid = v->pip_before_pid;
    v->pip_passed = false;
    v->pip_matches = 0;
    if (!passed || pid == 0) return;
    if (!opened || !clear) {
        pip_close_strays_soon(before, pid);
        return;
    }
    for (HWND w : engine_windows(pid)) {
        if (std::find(before.begin(), before.end(), w) != before.end() || pip_claimed_by_any(w) || !pip_window_fits(w, pid)) continue;
        v->pip_windows.push_back(w);
        pip_claimed.push_back(w);
    }
    v->pip_pid = pid;
}

// Closes the picture in picture windows the view opened that are still the same kind of
// window of the same process: the engine leaves a document's window open after the view is
// closed.
void pip_close_windows(wv_view* v) {
    for (HWND w : v->pip_windows) {
        if (pip_window_fits(w, v->pip_pid)) PostMessageW(w, WM_CLOSE, 0, 0);
    }
    pip_forget(v);
}

// "Back to tab" is told by two who do not wait for each other: the watch of the browser process hears the button and the
// window going, and the page says that its picture left. The two belong together when they come this close.
const ULONGLONG PICTURE_PAIR_MS = 1000;

// A browser process with a video's picture out, or one that left a moment ago.
struct PictureHost {
    DWORD pid = 0;
    std::shared_ptr<PictureWatch> watch;
    std::vector<wv_view*> views;
    // When the button was heard and no page had said yet that its picture left; 0 for none.
    ULONGLONG back_at = 0;
    // The window of the picture that is out, and where it was at first.
    HWND window = nullptr;
    RECT first{};
};
std::vector<PictureHost> pictures;

// Where the user last put a picture. The engine keeps that for one page only: the next video's goes to its corner.
RECT picture_place{};
bool picture_placed = false;

// The picture goes: where the user has it is kept. Its window is hidden by now, or about to be, and still has its place.
void picture_keep_place(PictureHost& h) {
    RECT now{};
    if (h.window && IsWindow(h.window) && !IsIconic(h.window) && GetWindowRect(h.window, &now) && picture_moved(h.first, now)) {
        picture_place = now;
        picture_placed = true;
    }
    h.window = nullptr;
}

// A new picture goes where the user had the last one, if that display is still there.
void picture_put(PictureHost& h) {
    h.window = picture_window(h.pid);
    if (!h.window || !GetWindowRect(h.window, &h.first)) return;
    HMONITOR on = picture_placed ? MonitorFromRect(&picture_place, MONITOR_DEFAULTTONULL) : nullptr;
    MONITORINFO info{};
    info.cbSize = sizeof info;
    if (!on || !GetMonitorInfoW(on, &info)) return;
    RECT to = picture_fit(picture_place, {h.first.right - h.first.left, h.first.bottom - h.first.top}, info.rcWork);
    // A window that comes to a display of another scale takes a new size there by itself; the second time it stays.
    for (int i = 0; i < 2; i++) {
        SetWindowPos(h.window, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(h.window, &h.first);
}

// Views that have no picture out need no watch, and a browser process with no such view has none.
void picture_drop(wv_view* v) {
    bool was_out = v->picture_out;
    v->picture_out = false;
    v->picture_left_at = 0;
    for (size_t i = pictures.size(); i-- > 0;) {
        auto& views = pictures[i].views;
        if (was_out && std::find(views.begin(), views.end(), v) != views.end()) picture_keep_place(pictures[i]);
        views.erase(std::remove(views.begin(), views.end(), v), views.end());
        if (!views.empty()) continue;
        picture_unwatch(pictures[i].watch);
        pictures.erase(pictures.begin() + i);
    }
}

void picture_back(wv_view* v) {
    picture_drop(v);
    send_later(v, WV_EVENT_PICTURE_BACK, 0);
}

// The button was heard. The picture still out is the one it closed; else the one that left last.
void picture_button(DWORD pid) {
    auto it = std::find_if(pictures.begin(), pictures.end(), [pid](const PictureHost& h) { return h.pid == pid; });
    if (it == pictures.end()) return;
    wv_view* last = nullptr;
    for (wv_view* v : it->views) {
        if (v->picture_out) {
            it->back_at = GetTickCount64();
            return;
        }
        if (GetTickCount64() - v->picture_left_at <= PICTURE_PAIR_MS && (!last || v->picture_left_at > last->picture_left_at)) last = v;
    }
    if (last) picture_back(last);
}

// A video of the view went into the picture window.
void picture_entered(wv_view* v) {
    DWORD pid = engine_pid(v);
    v->picture_out = true;
    v->picture_left_at = 0;
    if (pid == 0) return;
    auto it = std::find_if(pictures.begin(), pictures.end(), [pid](const PictureHost& h) { return h.pid == pid; });
    if (it == pictures.end()) {
        HWND to = poster;
        PictureHost host;
        host.pid = pid;
        host.watch = picture_watch(pid, [to, pid] {
            auto fn = new std::function<void()>([pid] { picture_button(pid); });
            if (!PostMessageW(to, WM_WV_CALL, 0, reinterpret_cast<LPARAM>(fn))) delete fn;
        });
        if (!host.watch) return;
        it = pictures.insert(pictures.end(), std::move(host));
    }
    // A press heard from now on is one on this picture.
    it->back_at = 0;
    for (wv_view* o : it->views) o->picture_left_at = 0;
    picture_keep_place(*it);
    picture_put(*it);
    if (std::find(it->views.begin(), it->views.end(), v) == it->views.end()) it->views.push_back(v);
}

// The page says that its picture left. The watch stays for as long as its word may still come.
void picture_left(wv_view* v) {
    if (!v->picture_out) return;
    v->picture_out = false;
    v->picture_left_at = GetTickCount64();
    for (auto& h : pictures) {
        if (std::find(h.views.begin(), h.views.end(), v) != h.views.end() &&
            std::none_of(h.views.begin(), h.views.end(), [](wv_view* o) { return o->picture_out; })) {
            picture_keep_place(h);
        }
    }
    for (auto& h : pictures) {
        if (h.back_at && GetTickCount64() - h.back_at <= PICTURE_PAIR_MS && std::find(h.views.begin(), h.views.end(), v) != h.views.end()) {
            picture_back(v);
            return;
        }
    }
    std::shared_ptr<bool> alive = v->alive;
    set_timer(static_cast<UINT>(PICTURE_PAIR_MS) + 100, [v, alive] {
        if (*alive && !v->picture_out && GetTickCount64() - v->picture_left_at > PICTURE_PAIR_MS) picture_drop(v);
    });
}

// Everything the view knew of a picture is out of date: its document is gone, or the view.
// A window let through for a request that was never answered is closed.
void pip_reset(wv_view* v) {
    bool passed = v->pip_before_valid && v->pip_passed;
    std::vector<HWND> before = std::move(v->pip_before);
    DWORD pid = v->pip_before_pid;
    v->pip_armed_at = 0;
    v->pip_before_valid = false;
    v->pip_before.clear();
    v->pip_passed = false;
    v->pip_matches = 0;
    pip_unwait(v);
    v->pip_top = false;
    for (auto& h : v->frames) h->pip = h->picture = false;
    pip_forget(v);
    picture_drop(v);
    if (passed) pip_close_strays_soon(before, pid);
}

// A picture closed, or the document that had it is gone: the bit stays while another
// document of the view still has one.
void pip_gone(wv_view* v) {
    if (v->pip_top) return;
    for (auto& h : v->frames) {
        if (h->pip) return;
    }
    pip_forget(v);
    if ((v->busy_bits & BUSY_PIP) == 0) return;
    v->busy_bits &= ~BUSY_PIP;
    send_busy(v);
}

// A camera, a microphone, a screen or a connection is in use while one document of the view uses it.
void live_changed(wv_view* v, FrameHook* from, int32_t bit, bool on) {
    int32_t& has = from ? from->live : v->live_top;
    has = on ? has | bit : has & ~bit;
    int32_t now = v->live_top;
    for (auto& h : v->frames) now |= h->live;
    now |= v->busy_bits & ~BUSY_ENDS;
    if (now == v->busy_bits) return;
    v->busy_bits = now;
    send_busy(v);
}

// A frame's document is gone (the frame went or committed another): what it used and its picture with it.
void frame_pip_gone(wv_view* v, FrameHook* h) {
    if (h->live) live_changed(v, h, BUSY_ENDS, false);
    if (h->picture) picture_drop(v);
    h->picture = false;
    if (!h->pip) return;
    h->pip = false;
    pip_gone(v);
}

// A press of an agent's that the page has not told of for this long (a busy page) never came to it.
const ULONGLONG AGENT_PRESS_MS = 6000;

// A report "goodnet-busy:<nonce>:<letter>": the view's nonce, one letter of the fixed set
// and nothing after it. Any other message is not ours, nor is one without the nonce
// (the page's own). from is the frame that posted it, null for the top document.
void busy_reported(wv_view* v, const wchar_t* s, FrameHook* from) {
    size_t n = wcslen(BUSY_PREFIX);
    if (v->nonce.empty() || wcsncmp(s, BUSY_PREFIX, n) != 0) return;
    s += n;
    if (wcsncmp(s, v->nonce.c_str(), v->nonce.size()) != 0 || s[v->nonce.size()] != L':') return;
    const wchar_t* r = s + v->nonce.size() + 1;
    if (!r[0] || r[1]) return;
    int32_t bit = 0;
    switch (r[0]) {
        case L'h': bit = BUSY_HID; break;
        case L'u': bit = BUSY_USB; break;
        case L's': bit = BUSY_SERIAL; break;
        case L'b': bit = BUSY_BLUETOOTH; break;
        case L'm': case L'M': live_changed(v, from, BUSY_MEDIA, r[0] == L'm'); return;
        case L'r': case L'R': live_changed(v, from, BUSY_RTC, r[0] == L'r'); return;
        case L'c': case L'C': live_changed(v, from, BUSY_CAMERA, r[0] == L'c'); return;
        case L'a': case L'A': live_changed(v, from, BUSY_MICROPHONE, r[0] == L'a'); return;
        // Told for each time the user has chosen what the page may share of the screen.
        case L'z': send_later(v, WV_EVENT_SCREEN_SHARED, 0); return;
        // Told for every file: the host notes when the last one was given.
        case L'f':
            v->busy_bits |= BUSY_FILES;
            send_busy(v);
            return;
        case L'e': bit = from ? BUSY_FRAME_EDITED : BUSY_EDITED; break;
        case L'p':
            if (from) from->pip = true;
            else v->pip_top = true;
            bit = BUSY_PIP;
            break;
        // A video went into the engine's picture window ('v') or left it ('w'). 'p' and 'q' are for that and for a
        // document's own window.
        case L'v':
            if (from) from->picture = true;
            picture_entered(v);
            return;
        case L'w':
            if (from) from->picture = false;
            picture_left(v);
            return;
        // The top document asked for a picture in picture window, with a click; its request
        // for the window follows, and its answer ('x' it opened, 'y' it was refused) ends the
        // request. A frame's request is never let through: it takes the route of any window.
        // A second request while one is unanswered adds to it, unless that one is older than
        // a request can be; then it counts as refused.
        case L'd':
            if (from) return;
            if (v->pip_before_valid && GetTickCount64() - v->pip_armed_at <= PIP_ARM_MS) return;
            if (v->pip_before_valid) pip_settled(v, false);
            v->pip_armed_at = GetTickCount64();
            v->pip_before_pid = engine_pid(v);
            v->pip_before = engine_windows(v->pip_before_pid);
            v->pip_before_valid = true;
            v->pip_matches = 0;
            v->pip_passed = false;
            return;
        case L'x':
            if (!from) pip_settled(v, true);
            return;
        case L'y':
            if (!from) pip_settled(v, false);
            return;
        // The user pressed the mouse, the screen or a key in the page or a frame: the activation
        // the page has now is the user's.
        case L'g':
            v->gesture_until = 0;
            v->kept = false;
            v->agent_pressed = v->agent_presses > 0 && GetTickCount64() - v->agent_press_at < AGENT_PRESS_MS;
            if (v->agent_pressed) {
                v->agent_presses--;
            } else if (v->tell_press) {
                v->tell_press = false;
                send_later(v, WV_EVENT_OWN_PRESS, 0);
            }
            return;
        case L'q':
            if (from) from->pip = false;
            else v->pip_top = false;
            pip_gone(v);
            return;
        default: return;
    }
    if ((v->busy_bits & bit) == bit) return;
    v->busy_bits |= bit;
    send_busy(v);
}

#ifdef WVSHIM_TEST
// Where the mouse is for a press in a frame, in pixels of the view, in place of the real one (wv_view_test_names).
bool g_names_mouse_set = false;
POINT g_names_mouse{};
#endif

// Where the mouse is in the view, in pixels from its corner.
POINT mouse_in_view(wv_view* v) {
#ifdef WVSHIM_TEST
    if (g_names_mouse_set) return g_names_mouse;
#endif
    POINT at{};
    HWND parent = nullptr;
    RECT b{};
    if (!GetCursorPos(&at) || FAILED(v->controller->get_ParentWindow(&parent)) || FAILED(v->controller->get_Bounds(&b))) return POINT{-1, -1};
    ScreenToClient(parent, &at);
    return POINT{at.x - b.left, at.y - b.top};
}

// A word of the part for names (names_script.h): the host gets the frame it came from, the address of the document, where the mouse
// is and the word as it is. Of a press an agent sent the host hears nothing.
void names_reported(wv_view* v, const wchar_t* s, FrameHook* from, ICoreWebView2WebMessageReceivedEventArgs* args) {
    size_t n = wcslen(BUSY_PREFIX), m = v->nonce.size();
    if (!v->names || !v->names_on || m == 0 || wcsncmp(s, BUSY_PREFIX, n) != 0) return;
    s += n;
    if (wcsncmp(s, v->nonce.c_str(), m) != 0 || s[m] != L':' || s[m + 1] != L'n' || !s[m + 2]) return;
    s += m + 2;
    if (*s == L'i' && v->agent_pressed) return;
    LPWSTR source = nullptr;
    if (FAILED(args->get_Source(&source)) || !source) return;
    if (from && from->names_id == 0) from->names_id = ++v->names_frames;
    POINT at = mouse_in_view(v);
    std::wstring word = std::wstring(source) + L"\n" + std::to_wstring(at.x) + L"\n" + std::to_wstring(at.y) + L"\n" + s;
    CoTaskMemFree(source);
    if (word.size() <= CONTENT_MESSAGE_UNITS) send_later_text(v, WV_EVENT_NAMES, from ? from->names_id : 0, word.c_str());
}

std::wstring json_whole(const std::wstring& s);

// A script that says a word to busy_script in the document it runs in.
std::wstring ear_call(wv_view* v, const std::wstring& word) {
    return L"typeof " + v->ear + L" === 'function' && " + v->ear + L"(" + json_whole(word) + L")";
}

HRESULT names_say(wv_view* v, int32_t frame, const wchar_t* text) {
    std::wstring say = ear_call(v, text);
    HRESULT hr = frame > 0 ? E_NOT_SET : S_OK;
    if (frame <= 0) hr = v->web->ExecuteScript(say.c_str(), nullptr);
    if (frame == 0) return hr;
    for (auto& h : v->frames) {
        ComPtr<ICoreWebView2Frame2> f2;
        if ((frame > 0 && h->names_id != frame) || FAILED(h->frame.As(&f2))) continue;
        HRESULT one = f2->ExecuteScript(say.c_str(), nullptr);
        if (frame > 0) return one;
    }
    return hr;
}

// A row of the list is lit or not. Enter does not come here: the engine gives it to the page alone, whose script keeps it.
void names_lit(wv_view* v, bool lit) {
    v->names_list = lit ? 2 : 1;
    names_say(v, v->names_frame, lit ? L"u1" : L"u0");
}

// A key while goodnet's list of names is up: true for one the list has, which the page then does not see, down or up.
bool names_key(wv_view* v, UINT vk, bool down, int32_t mods, bool win) {
    if (!down) {
        if (v->names_down != vk) return false;
        v->names_down = 0;
        return true;
    }
    if (v->names_list == 0 || win) return false;
    bool lit = v->names_list == 2, plain = mods == 0;
    if (!(plain && (vk == VK_UP || vk == VK_DOWN || vk == VK_ESCAPE)) && !(lit && mods == WV_MOD_SHIFT && vk == VK_DELETE)) return false;
    // At once: the next key may come before the host has lit a row.
    if ((vk == VK_UP || vk == VK_DOWN) && !lit) names_lit(v, true);
    if (vk == VK_ESCAPE) v->names_list = 0;
    v->names_down = vk;
    send_later(v, WV_EVENT_NAMES_KEY, static_cast<int32_t>(vk));
    return true;
}

// A file name that is only a name: no path, no characters Windows refuses, no reserved
// device name, no trailing dots or spaces.
// A character that shows nothing or reorders what is shown round it: bidirectional controls
// (a name that reads "txt.exe" backwards), zero-width and other format characters.
bool format_char(wchar_t c) {
    return c == 0x00AD || c == 0x061C || c == 0x180E || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB) || (c >= 0x0080 && c <= 0x009F);
}

bool name_ends_with(const std::wstring& s, const wchar_t* suffix) {
    size_t n = wcslen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Names the shell acts on when a folder shows them, or opens like a program: they are saved
// under another name.
bool shell_name(const std::wstring& name) {
    std::wstring low;
    for (wchar_t ch : name) low.push_back(static_cast<wchar_t>(towlower(ch)));
    if (low == L"desktop.ini") return true;
    static const wchar_t* ends[] = {L".lnk", L".url", L".scf", L".library-ms", L".searchconnector-ms", L".website", L".search-ms"};
    for (auto e : ends) if (name_ends_with(low, e)) return true;
    return false;
}

// The types that can run programs on the PC. This is the one list: the engine's own security
// window is left to every download of one of them (see dl_route), the host's warnings read it
// back through wv_download_risky_types, and the tests hold it to a table of the same text.
const wchar_t* const RISKY_TYPES[] = {
    L".exe", L".com", L".scr", L".pif", L".msi", L".msix", L".msixbundle", L".appx", L".appxbundle", L".appinstaller",
    L".application", L".bat", L".cmd", L".ps1", L".psm1", L".vbs", L".vbe", L".js", L".jse", L".wsf", L".wsh", L".hta",
    L".cpl", L".msc", L".reg", L".lnk", L".url", L".scf", L".jar", L".dll", L".sys", L".iso", L".img", L".vhd", L".vhdx",
    L".docm", L".xlsm", L".pptm", L".chm", L".settingcontent-ms", L".library-ms",
    L".msp", L".ocx", L".xll", L".vsto", L".appref-ms", L".rdp", L".diagcab", L".inf", L".py", L".pyw", L".ws", L".wsc",
    L".ps1xml", L".psc1",
    L".sct", L".shb", L".shs", L".gadget", L".msh", L".msh1", L".msh2", L".mshxml", L".ps2", L".psc2", L".psm2",
    L".ade", L".adp", L".mde", L".accde", L".mdb", L".hlp", L".jnlp", L".xbap", L".slk", L".iqy", L".xla", L".xlam",
    L".xltm", L".dotm", L".potm", L".ppam", L".ppsm", L".sldm",
    // The same kinds of file under another name: a site link, a search that reaches a server, a settings link, Python in
    // an archive, an update package, a sandbox with commands of its own, a theme with files of another computer.
    L".website", L".search-ms", L".searchconnector-ms", L".appcontent-ms", L".pyz", L".pyzw", L".msu", L".wsb",
    L".theme", L".themepack", L".deskthemepack", L".xlsb", L".wll"
};

// The last extension of a name, in lower case, with the trailing dots and spaces left out;
// empty when there is none (a name that only starts with a dot has none).
std::wstring name_extension(const std::wstring& name) {
    size_t n = name.size();
    while (n > 0 && (name[n - 1] == L'.' || name[n - 1] == L' ')) n--;
    for (size_t i = n; i-- > 0;) {
        wchar_t c = name[i];
        if (c == L'\\' || c == L'/') return std::wstring();
        if (c == L'.' && i > 0) {
            std::wstring e = name.substr(i, n - i);
            for (auto& ch : e) ch = static_cast<wchar_t>(towlower(ch));
            return e;
        }
    }
    return std::wstring();
}

// Whether a file of this name can run programs.
bool risky_name(const std::wstring& name) {
    std::wstring e = name_extension(name);
    if (e.empty()) return false;
    for (auto t : RISKY_TYPES) {
        if (e == t) return true;
    }
    return false;
}

std::wstring plain_file_name(const std::wstring& full) {
    size_t cut = full.find_last_of(L"\\/");
    std::wstring raw = cut == std::wstring::npos ? full : full.substr(cut + 1);
    std::wstring name;
    for (wchar_t ch : raw) if (!format_char(ch)) name.push_back(ch);
    for (auto& ch : name) {
        if (ch < 32 || wcschr(L"<>:\"/\\|?*", ch)) ch = L'_';
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    if (name.empty()) name = L"download";
    std::wstring base = name.substr(0, name.find(L'.'));
    for (auto& ch : base) ch = static_cast<wchar_t>(towupper(ch));
    static const wchar_t* reserved[] = {L"CON", L"PRN", L"AUX", L"NUL"};
    bool bad = false;
    for (auto r : reserved) bad = bad || base == r;
    if (base.size() == 4 && (base.compare(0, 3, L"COM") == 0 || base.compare(0, 3, L"LPT") == 0) && base[3] >= L'0' && base[3] <= L'9') bad = true;
    if (bad) name = L"_" + name;
    if (shell_name(name)) name += L".download";
    return name;
}

// The engine may connect for a navigation before it tells that the navigation starts.
const ULONGLONG AGENT_EARLY_MS = 3000;
bool agent_url_ok(const std::wstring& url, bool allow_local, bool frame);
std::wstring net_target(const std::wstring& url);
const std::shared_ptr<AgentNet>& net_of(wv_view* v);

// What is added to the name of a file until all of it is there. The engine would write under the file's own name from the
// first byte on, and what a crash leaves would look like the whole.
const std::wstring PART_END = L".crdownload";

// The other types the engine may look into before it lets a file go, besides RISKY_TYPES.
const wchar_t* const CHECKED_TYPES[] = {
    L".zip", L".zipx", L".rar", L".7z", L".tar", L".gz", L".tgz", L".bz2", L".tbz2", L".xz", L".txz", L".z", L".lzh", L".lha", L".lzma",
    L".arj", L".ace", L".cab", L".wim", L".vmdk", L".apk", L".crx", L".xpi", L".dmg", L".pkg", L".deb", L".rpm", L".sh", L".pl", L".rb",
    L".doc", L".docx", L".dot", L".dotx", L".xls", L".xlsx", L".xlsb", L".xlt", L".xltx", L".ppt", L".pptx", L".pps", L".ppsx", L".pot",
    L".potx", L".rtf", L".pdf", L".htm", L".html", L".xht", L".xhtml", L".mht", L".mhtml", L".svg", L".xml", L".xsl", L".swf",
};

std::wstring part_name(const std::wstring& path, int n = 0);
bool name_awaited(const std::wstring& path);

bool file_there(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Whether a file or folder is there, or a download that is to have that name is under way, here or in another browser.
bool name_taken(const std::wstring& path) {
    return file_there(path) || file_there(part_name(path)) || file_there(path + PART_END) || name_awaited(path);
}

// The most names tried for one download before it is cancelled.
const int NAME_TRIES = 999;

// Sends a download of a view with a download folder there: the file keeps its suggested name
// (made plain, and numbered when it exists), and the browser shows nothing about it. Where
// the name cannot be had the download is cancelled rather than left to the default folder.
// held is set for a name of a risky type, which is left to the browser's own window like any
// other page's. False when it was cancelled.
bool route_download(wv_view* v, ICoreWebView2DownloadStartingEventArgs* args, std::wstring& target, bool& held) {
    LPWSTR path = nullptr;
    if (FAILED(args->get_ResultFilePath(&path)) || !path) {
        args->put_Cancel(TRUE);
        return false;
    }
    target = path;
    CoTaskMemFree(path);
    if (v->download_dir.empty()) return true;
    std::wstring name = plain_file_name(target);
    target = v->download_dir + L"\\" + name;
    size_t dot = name.find_last_of(L'.');
    std::wstring stem = dot == std::wstring::npos || dot == 0 ? name : name.substr(0, dot);
    std::wstring ext = dot == std::wstring::npos || dot == 0 ? L"" : name.substr(dot);
    int n = 1;
    for (; n <= NAME_TRIES && name_taken(target); n++) {
        target = v->download_dir + L"\\" + stem + L" (" + std::to_wstring(n) + L")" + ext;
    }
    if (n > NAME_TRIES && name_taken(target)) {
        args->put_Cancel(TRUE);
        return false;
    }
    held = risky_name(name);
    args->put_Handled(held ? FALSE : TRUE);
    return true;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

// An address as one line of a mark: no control characters.
std::string mark_line(const std::wstring& w) {
    std::wstring clean;
    for (wchar_t c : w) clean.push_back(c < 32 ? L' ' : c);
    return to_utf8(clean);
}

bool read_mark(const std::wstring& file, std::string& out) {
    std::wstring stream = file + L":Zone.Identifier";
    HANDLE h = CreateFileW(stream.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[2048] = {};
    DWORD got = 0;
    bool ok = ReadFile(h, buf, sizeof(buf) - 1, &got, nullptr) != 0;
    CloseHandle(h);
    if (ok) out.assign(buf, got);
    return ok;
}

// Whether a mark's text puts the file in the internet zone: a line that is exactly ZoneId=3
// (the key without regard to case), not a longer number or the words inside another line.
bool mark_zone3(const std::string& text) {
    size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        size_t from = at, to = end;
        while (from < to && (text[from] == ' ' || text[from] == '\t')) from++;
        while (to > from && (text[to - 1] == '\r' || text[to - 1] == ' ' || text[to - 1] == '\t')) to--;
        if (to - from == 8 && _strnicmp(text.c_str() + from, "ZoneId=3", 8) == 0) return true;
        at = end + 1;
    }
    return false;
}

// Replaces the file's mark by text. A file system without streams (FAT) takes none.
bool write_mark(const std::wstring& file, const std::string& text) {
    std::wstring stream = file + L":Zone.Identifier";
    HANDLE h = CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        char msg[64];
        snprintf(msg, sizeof(msg), "wvshim: Mark of the Web not written, error %lu\n", GetLastError());
        OutputDebugStringA(msg);
        return false;
    }
    DWORD put = 0;
    bool ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size();
    if (!ok) {
        char msg[64];
        snprintf(msg, sizeof(msg), "wvshim: Mark of the Web write failed, error %lu\n", GetLastError());
        OutputDebugStringA(msg);
    }
    CloseHandle(h);
    return ok;
}

// The Mark of the Web of a finished file: the stream the shell reads to know the file came
// from the internet. The browser writes it before it says a download is done; if it is not
// there or says less than the internet zone, it is written here, with the addresses given.
// False when the file carries none.
bool ensure_mark(const std::wstring& file, const std::wstring& host, const std::wstring& referrer) {
    std::string now;
    if (read_mark(file, now) && mark_zone3(now)) return true;
    std::string text = "[ZoneTransfer]\r\nZoneId=3\r\n";
    if (!referrer.empty()) text += "ReferrerUrl=" + mark_line(referrer) + "\r\n";
    if (!host.empty()) text += "HostUrl=" + mark_line(host) + "\r\n";
    return write_mark(file, text);
}

// The mark of a private download: the zone and nothing about where the file came from.
// When it cannot be written the browser's own mark is put back, and the answer is whether the
// file carries the internet zone now.
bool private_mark(const std::wstring& file) {
    std::string old;
    bool had = read_mark(file, old);
    if (write_mark(file, "[ZoneTransfer]\r\nZoneId=3\r\n")) return true;
    if (had) write_mark(file, old);
    std::string now;
    return read_mark(file, now) && mark_zone3(now);
}

// An address without the user name and password it may carry (scheme://user:pass@host/...):
// they are never kept in a row or a mark.
std::wstring strip_userinfo(const std::wstring& url) {
    size_t s = url.find(L"://");
    if (s == std::wstring::npos) return url;
    size_t from = s + 3;
    size_t end = url.find_first_of(L"/?#", from);
    if (end == std::wstring::npos) end = url.size();
    size_t at = url.rfind(L'@', end > 0 ? end - 1 : 0);
    if (at == std::wstring::npos || at < from || at >= end) return url;
    return url.substr(0, from) + url.substr(at + 1);
}

// An address as a navigation and the download it became are compared: without a user name or
// a fragment.
std::wstring nav_address(const std::wstring& url) {
    return strip_userinfo(without_fragment(url));
}

// A path goodnet opens or shows: a drive letter, a separator, no other colon (which would
// name a stream) and no character a path cannot hold.
bool drive_path(const std::wstring& p) {
    if (p.size() < 4 || p.size() > 32767) return false;
    wchar_t d = p[0];
    if (!((d >= L'A' && d <= L'Z') || (d >= L'a' && d <= L'z')) || p[1] != L':' || (p[2] != L'\\' && p[2] != L'/')) return false;
    if (p.find(L':', 2) != std::wstring::npos) return false;
    for (wchar_t c : p) {
        if (c < 32 || wcschr(L"<>\"|?*", c)) return false;
    }
    return true;
}

// An existing file that is not a folder or a device.
bool regular_file(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0;
}

std::wstring download_folder_set;

// Where files are saved: the folder the host chose, else the user's Downloads folder as
// Windows knows it.
std::wstring dl_folder() {
    std::wstring f = download_folder_set;
    if (f.empty()) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, &p)) && p) f = p;
        CoTaskMemFree(p);
    }
    while (f.size() > 3 && (f.back() == L'\\' || f.back() == L'/')) f.pop_back();
    return f;
}

std::wstring cut_units(const std::wstring& s, size_t n) {
    if (s.size() <= n) return s;
    size_t k = n;
    if (k > 0 && s[k - 1] >= 0xD800 && s[k - 1] <= 0xDBFF) k--;
    return s.substr(0, k);
}

const size_t DL_PATH_UNITS = 259;
const size_t DL_NAME_UNITS = 128;

// The most units of a name that fit in dir with the whole path within 259 and the name
// within 128; 0 when the folder leaves no room.
size_t name_room(const std::wstring& dir) {
    size_t room = dir.size() + 1;
    if (room + 8 > DL_PATH_UNITS) return 0;
    return std::min<size_t>(DL_NAME_UNITS, DL_PATH_UNITS - room);
}

// name cut to fit in dir, its extension kept; empty when it cannot.
std::wstring fit_name(const std::wstring& dir, const std::wstring& name) {
    size_t limit = name_room(dir);
    if (limit == 0) return std::wstring();
    if (name.size() <= limit) return name;
    size_t dot = name.find_last_of(L'.');
    std::wstring ext = dot != std::wstring::npos && dot > 0 && name.size() - dot <= 16 ? name.substr(dot) : std::wstring();
    std::wstring stem = ext.empty() ? name : name.substr(0, dot);
    stem = cut_units(stem, limit - ext.size());
    while (!stem.empty() && (stem.back() == L'.' || stem.back() == L' ')) stem.pop_back();
    if (stem.empty()) stem = L"download";
    return stem + ext;
}

// dir\name, numbered " (1)" and on while a file or a download is there. False when none is free.
bool unique_target(const std::wstring& dir, const std::wstring& name, std::wstring& out) {
    out = dir + L"\\" + name;
    if (!name_taken(out)) return true;
    size_t dot = name.find_last_of(L'.');
    std::wstring stem = dot == std::wstring::npos || dot == 0 ? name : name.substr(0, dot);
    std::wstring ext = dot == std::wstring::npos || dot == 0 ? std::wstring() : name.substr(dot);
    size_t limit = name_room(dir);
    for (int n = 1; n <= NAME_TRIES; n++) {
        std::wstring tail = L" (" + std::to_wstring(n) + L")" + ext;
        if (limit <= tail.size()) return false;
        out = dir + L"\\" + cut_units(stem, limit - tail.size()) + tail;
        if (!name_taken(out)) return true;
    }
    return false;
}

// The folder a path is in: the text before its last separator, down to a root.
std::wstring folder_part(const std::wstring& path) {
    size_t cut = path.find_last_of(L"\\/");
    std::wstring f = cut == std::wstring::npos ? std::wstring() : path.substr(0, cut);
    while (f.size() > 3 && (f.back() == L'\\' || f.back() == L'/')) f.pop_back();
    return f;
}

// The path a file is written to until it is whole: "a.mp4.crdownload", or "setup.crdownload.exe" for a type the engine
// checks. It tells the type by the name it writes to, and would let any program pass under another ending. A long name
// is cut for it; empty when the folder leaves no room.
std::wstring part_name(const std::wstring& path, int n) {
    std::wstring ext = name_extension(path);
    bool checked = risky_name(path);
    for (auto t : CHECKED_TYPES) checked = checked || ext == t;
    size_t from = path.find_last_of(L"\\/") + 1;
    size_t dot = checked ? path.find_last_of(L'.') : path.size();
    std::wstring end = (n ? L" (" + std::to_wstring(n) + L")" : std::wstring()) + PART_END + path.substr(dot);
    if (from + end.size() >= DL_PATH_UNITS) return std::wstring();
    return path.substr(0, from) + cut_units(path.substr(from, dot - from), DL_PATH_UNITS - from - end.size()) + end;
}

// The free one of these; empty when there is none, and then the engine writes under the file's own name.
std::wstring part_of(const std::wstring& path) {
    for (int n = 0; n <= NAME_TRIES; n++) {
        std::wstring part = part_name(path, n);
        if (part.empty()) return part;
        if (!file_there(part) && !name_awaited(part)) return part;
    }
    return std::wstring();
}

// The name the engine numbered as a file of that name is there: "a.txt" for its "a (1).txt" while a.txt is there or on
// its way; else the name itself. It does not know the names downloads here still wait for, and its next number may be
// one of them.
std::wstring unnumbered(const std::wstring& dir, const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    std::wstring ext = dot == std::wstring::npos || dot == 0 ? std::wstring() : name.substr(dot);
    std::wstring stem = name.substr(0, name.size() - ext.size());
    size_t from = stem.rfind(L" (");
    // Two digits at most: a year in a name is no number of the engine's.
    size_t digits = from == std::wstring::npos ? 0 : stem.size() - from - 3;
    if (digits < 1 || digits > 2 || from == 0 || stem.back() != L')' || stem[from + 2] == L'0') return name;
    for (size_t i = from + 2; i < from + 2 + digits; i++) {
        if (stem[i] < L'0' || stem[i] > L'9') return name;
    }
    std::wstring plain = stem.substr(0, from) + ext;
    return name_taken(dir + L"\\" + plain) ? plain : name;
}

// The path a download that follows an answer is saved to: its own name in the answer's folder,
// numbered when taken. False when there is no room for it there.
bool follow_target(const std::wstring& folder, const std::wstring& name, std::wstring& target) {
    std::wstring fit = fit_name(folder, name);
    return !fit.empty() && unique_target(folder, fit, target);
}

// The origin of an address ("https://a.example"), or the address itself when it has none.
std::wstring origin_part(const std::wstring& url) {
    size_t scheme = url.find(L"://");
    if (scheme == std::wstring::npos) return url;
    size_t slash = url.find(L'/', scheme + 3);
    return slash == std::wstring::npos ? url : url.substr(0, slash);
}

// The top-level window of a view, which the save dialog opens over; 0 for none (the hidden view).
int64_t view_owner(wv_view* v) {
    HWND parent = nullptr;
    if (!v || !v->controller || FAILED(v->controller->get_ParentWindow(&parent)) || !parent) return 0;
    return static_cast<int64_t>(reinterpret_cast<uintptr_t>(GetAncestor(parent, GA_ROOT)));
}

int64_t unix_ms() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<int64_t>((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}

const ULONGLONG DL_PROGRESS_MS = 250;
const UINT DL_REVIEW_MS = 2000;
// The most downloads a page may start for one click of the user without asking, and how many of the
// rest wait for the answer.
const int32_t AUTO_DOWNLOADS = 5;
const size_t HELD_DOWNLOADS = 200;
// A download that is not held and sits at its full size this long is cancelled.
const UINT DL_STALL_MS = 30000;
// A download that lost its connection is started again by the engine at once, a few times. One it has not started again
// for this long is over.
const UINT DL_LOST_MS = 5000;
// So many starts in a row that came no further mean that there is nothing to go on from.
const int32_t DL_NO_FURTHER = 2;
// How often the file of a download the engine says nothing about is looked at (dl_look).
const UINT DL_LOOK_MS = 500;

// The downloads going on, by handle.
std::map<int32_t, std::shared_ptr<DlRec>> downloads_live;
int32_t last_download = 0;
// Views closed while a download of theirs goes on.
std::vector<std::shared_ptr<Origin>> parked_views;
// Every view that is made and not yet gone, to find one the user can see.
std::vector<wv_view*> all_views;
void forget_profile(wv_view* view);
HWND park_window = nullptr;
wv_download_fn download_fn = nullptr;
void* download_user = nullptr;
// The host is asked where each download is saved while download_asking is on (wv_downloads_asking).
wv_ask_fn download_ask_fn = nullptr;
void* download_ask_user = nullptr;
bool download_asking = false;

// How long Windows is asked for a finished file's own name, and how often: a virus scanner holds a fresh file for a
// moment. The file the user chose to replace is more likely open in a program, which takes longer than anyone waits.
const ULONGLONG DL_NAME_MS = 10000, DL_REPLACE_MS = 2000;
const UINT DL_NAME_TRY_MS = 100;

// Whether a download under way is to have this name, or has it until it is whole.
bool name_awaited(const std::wstring& path) {
    for (auto& kv : downloads_live) {
        if (_wcsicmp(kv.second->path.c_str(), path.c_str()) == 0 || _wcsicmp(kv.second->part.c_str(), path.c_str()) == 0) return true;
    }
    return false;
}

// Where the engine writes the file.
const std::wstring& dl_disk(const DlRec& d) {
    return d.part.empty() ? d.path : d.part;
}

// The row the host is told: see wvshim.h (DOWNLOAD).
void dl_pack(const DlRec& d, std::vector<uint8_t>& out) {
    auto put64 = [&](int64_t x) {
        const uint8_t* b = reinterpret_cast<const uint8_t*>(&x);
        out.insert(out.end(), b, b + 8);
    };
    auto text = [&](const std::wstring& s) {
        uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 8192));
        const uint8_t* len = reinterpret_cast<const uint8_t*>(&n);
        out.insert(out.end(), len, len + 2);
        const uint8_t* b = reinterpret_cast<const uint8_t*>(s.data());
        out.insert(out.end(), b, b + static_cast<size_t>(n) * 2);
    };
    put64(d.start_ms);
    put64(d.end_ms);
    put64(d.total);
    put64(d.received);
    out.push_back(static_cast<uint8_t>(d.state));
    out.push_back(static_cast<uint8_t>((d.priv ? 1 : 0) | (d.agent ? 2 : 0) | (d.mark_failed ? 4 : 0) | (d.review ? 8 : 0) | (d.held ? 16 : 0) | (d.stalled ? 32 : 0) | (d.no_view ? 64 : 0) | (d.lost ? 128 : 0)));
    text(d.url);
    text(d.referrer);
    text(d.path);
    text(d.mime);
    put64(static_cast<int64_t>(d.from_view));
    out.push_back(static_cast<uint8_t>(d.why));
    out.push_back(static_cast<uint8_t>((d.kept ? 1 : 0) | (d.beside ? 2 : 0)));
}

// Tells the host about the download, from the message loop; what it reads is the download as
// it is by then.
void dl_send(const std::shared_ptr<DlRec>& d) {
    d->sent_at = GetTickCount64();
    post([d] {
        if (!download_fn) return;
        std::vector<uint8_t> row;
        dl_pack(*d, row);
        download_fn(download_user, d->handle, row.data(), static_cast<int32_t>(row.size()));
    });
}

int32_t dl_state_of(ICoreWebView2DownloadOperation* op) {
    COREWEBVIEW2_DOWNLOAD_STATE s = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
    if (FAILED(op->get_State(&s))) return DL_FAILED;
    if (s == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) return DL_IN_PROGRESS;
    if (s == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) return DL_COMPLETE;
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    op->get_InterruptReason(&r);
    if (r == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_PAUSED) return DL_PAUSED;
    if (r == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED) return DL_CANCELLED;
    BOOL can = FALSE;
    op->get_CanResume(&can);
    return can ? DL_INTERRUPTED : DL_FAILED;
}

void close_origin(const std::shared_ptr<Origin>& o) {
    parked_views.erase(std::remove(parked_views.begin(), parked_views.end(), o), parked_views.end());
    if (o->controller) {
        o->controller->Close();
        o->controller.Reset();
    }
    // The dialogs of frames that ended are answered after the close.
    for (auto& held : o->orphans) held.deferral->Complete();
    o->orphans.clear();
}

void dl_unhook(const std::shared_ptr<DlRec>& d) {
    if (d->has_state) d->op->remove_StateChanged(d->state_token);
    if (d->has_bytes) d->op->remove_BytesReceivedChanged(d->bytes_token);
    d->has_state = d->has_bytes = false;
}

// The download is over, whichever way: its handlers go, its last row is sent, and a view
// kept for it is let go.
void dl_end(const std::shared_ptr<DlRec>& d) {
    d->ended = true;
    d->end_ms = unix_ms();
    d->review = false;
    kill_timer(d->review_timer);
    d->review_timer = 0;
    kill_timer(d->lost_timer);
    d->lost_timer = 0;
    kill_timer(d->look_timer);
    d->look_timer = 0;
    kill_timer(d->name_timer);
    d->name_timer = 0;
    dl_unhook(d);
    downloads_live.erase(d->handle);
    if (d->v) {
        auto& ops = d->v->download_ops;
        ops.erase(std::remove(ops.begin(), ops.end(), d), ops.end());
    }
    dl_send(d);
    // The operation is let go of once its own event is over.
    post([d] {});
    auto o = d->origin;
    if (o && o->parked && o->live <= 0) post([o] { close_origin(o); });
}

// A finished file: where it ended, and its mark, which goes with it when it gets its name.
void dl_finished(DlRec& d) {
    LPWSTR p = nullptr;
    if (SUCCEEDED(d.op->get_ResultFilePath(&p)) && p && file_there(p)) (d.part.empty() ? d.path : d.part) = p;
    CoTaskMemFree(p);
    std::wstring file = dl_disk(d);
    // A file that is not there has nothing to mark, and writing the stream would make one.
    if (file.empty() || !regular_file(file)) {
        d.mark_failed = false;
        return;
    }
    if (d.agent) d.mark_failed = !ensure_mark(file, L"about:internet", L"");
    else if (d.priv) d.mark_failed = !private_mark(file);
    else {
        bool plain = d.url.compare(0, 5, L"data:") == 0 || d.url.compare(0, 5, L"blob:") == 0;
        d.mark_failed = !ensure_mark(file, plain ? L"about:internet" : d.url, d.referrer);
    }
}

// Whether a program has the file open so that it cannot be replaced.
bool held_open(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return true;
    CloseHandle(h);
    return false;
}

// Gives the whole file its own name, or the next free one like it when that was taken meanwhile. False when Windows
// refuses it and may not a moment later; with last, or once that has gone on for too long, the file keeps the name it has.
bool dl_take_name(DlRec& d, bool last) {
    if (d.part.empty()) return true;
    if (!regular_file(d.part)) {
        // Taken away meanwhile, as by a virus scanner that found something.
        d.part.clear();
        return true;
    }
    ULONGLONG waited = GetTickCount64() - d.whole_at;
    std::wstring folder = folder_part(d.path), name = d.path.substr(d.path.find_last_of(L"\\/") + 1), to = d.path;
    for (int32_t tries = 0; tries < 3; tries++) {
        if (MoveFileExW(d.part.c_str(), to.c_str(), d.replace && !d.beside ? MOVEFILE_REPLACE_EXISTING : 0)) {
            d.path = to;
            d.part.clear();
            return true;
        }
        if (!file_there(to)) break;
        if (d.replace && !d.beside) {
            if (!last && waited < (held_open(to) ? DL_REPLACE_MS : DL_NAME_MS / 2)) return false;
            d.beside = true;
        }
        // The names of the parts are out of the way here: this download's own would stand in it.
        std::wstring part = d.part, path = d.path;
        d.path.clear();
        d.part.clear();
        bool found = unique_target(folder, unnumbered(folder, name), to);
        d.part = part;
        d.path = path;
        if (!found) break;
    }
    if (!last && waited < DL_NAME_MS) return false;
    d.kept = true;
    d.beside = false;
    d.path = d.part;
    d.part.clear();
    return true;
}

// Whether the download goes on; the view is told when its count passes between none and some.
void dl_set_live(const std::shared_ptr<DlRec>& d, bool live) {
    if (live == d->live) return;
    d->live = live;
    if (d->v) {
        bool was = d->v->downloads > 0;
        d->v->downloads += live ? 1 : -1;
        if (was != (d->v->downloads > 0)) send_busy(d->v);
    }
    if (d->origin) d->origin->live += live ? 1 : -1;
}

// A whole file gets its own name, and then the download is complete. While Windows refuses the name the row still goes on,
// at its full size.
void dl_name(const std::shared_ptr<DlRec>& d, bool last) {
    kill_timer(d->name_timer);
    d->name_timer = 0;
    if (dl_take_name(*d, last)) {
        d->state = DL_COMPLETE;
        dl_set_live(d, false);
        dl_end(d);
        return;
    }
    std::weak_ptr<DlRec> w = d;
    d->name_timer = set_timer(DL_NAME_TRY_MS, [w] {
        auto s = w.lock();
        if (s && !s->ended) dl_name(s, false);
    });
}

// The engine is done with the file: all of it is there.
void dl_whole(const std::shared_ptr<DlRec>& d) {
    d->whole_at = GetTickCount64();
    d->state = DL_IN_PROGRESS;
    d->review = false;
    kill_timer(d->review_timer);
    d->review_timer = 0;
    dl_finished(*d);
    dl_name(d, false);
    if (d->ended) return;
    dl_set_live(d, true);
    dl_send(d);
}

// The download cannot go on (its browser is gone).
void dl_fail(const std::shared_ptr<DlRec>& d) {
    if (d->ended) return;
    if (d->whole_at) {
        dl_name(d, true);
        return;
    }
    dl_set_live(d, false);
    d->state = DL_FAILED;
    dl_end(d);
}

// The download is cancelled and ends as Failed with a reason the row shows: stalled (it sat at
// its full size with nothing to wait for), or no view for the browser's own window to show in.
void dl_stop(const std::shared_ptr<DlRec>& d, bool stalled) {
    if (d->ended) return;
    d->stalled = stalled;
    d->no_view = !stalled;
    if (d->op) d->op->Cancel();
    dl_fail(d);
}

// Whether the operation was cut off: the engine gives the reason and still calls it in progress, as it starts the
// download again under another operation, and goes on doing so once it has given up.
bool dl_cut_off(ICoreWebView2DownloadOperation* op) {
    COREWEBVIEW2_DOWNLOAD_STATE s = COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    return SUCCEEDED(op->get_State(&s)) && s == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS && SUCCEEDED(op->get_InterruptReason(&r)) &&
           r != COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
}

void dl_update(const std::shared_ptr<DlRec>& d);

// Whether the user may resume a download the engine ended: not one whose end could not be told from its file
// (see dl_look), nor an agent's, which has nobody to press Resume.
bool dl_resumable(const DlRec& d) {
    return !d.agent && !d.held && d.total > 0 && d.no_further < DL_NO_FURTHER;
}

// Waits from the last news of a download that was cut off for the engine to start it again. When it does not, the row
// waits for the user's Resume, or ends as Failed when there is nothing to go on from.
void dl_watch_lost(const std::shared_ptr<DlRec>& d) {
    kill_timer(d->lost_timer);
    d->lost_timer = 0;
    if (d->broken || d->blind || !dl_cut_off(d->op.Get())) return;
    std::weak_ptr<DlRec> w = d;
    d->lost_timer = set_timer(DL_LOST_MS, [w] {
        auto s = w.lock();
        if (!s) return;
        s->lost_timer = 0;
        if (s->ended || !s->op || !dl_cut_off(s->op.Get())) return;
        // The engine says it cannot be resumed, yet takes Resume and asks for the rest. An agent has
        // nobody to press it.
        if (s->no_further < DL_NO_FURTHER && s->received > 0 && !s->agent) {
            s->broken = true;
            dl_update(s);
            return;
        }
        s->lost = true;
        s->op->Cancel();
        dl_fail(s);
    });
}

// A view of the download's own profile (its engine) that the user can see: the browser's window
// shows there. Not the view the download started in, which may be parked or a popup that closed.
wv_view* visible_view_for(const DlRec& d) {
    if (!d.origin || !d.origin->env_alive) return nullptr;
    for (wv_view* v : all_views) {
        if (v->closing || v->dead || !v->controller || !v->web || !v->origin || v->origin->env_alive != d.origin->env_alive) continue;
        BOOL shown = FALSE;
        if (SUCCEEDED(v->controller->get_IsVisible(&shown)) && shown) return v;
    }
    return nullptr;
}

// Opens the browser's own window on a visible view of the download's profile. False when there
// is none or it would not open.
bool dl_open_review(const std::shared_ptr<DlRec>& d) {
    wv_view* v = visible_view_for(*d);
    if (!v) return false;
    ComPtr<ICoreWebView2_9> web9;
    return SUCCEEDED(v->web.As(&web9)) && SUCCEEDED(web9->OpenDefaultDownloadDialog());
}

// A view came, or became visible: the windows that waited for one open.
void dl_review_pending() {
    std::vector<std::shared_ptr<DlRec>> waiting;
    for (auto& kv : downloads_live) {
        if (kv.second->review_wanted) waiting.push_back(kv.second);
    }
    for (auto& d : waiting) {
        if (!d->ended && dl_open_review(d)) d->review_wanted = false;
    }
}

// The engine said something about the download: its state and its bytes are read again, the
// view told when its count of downloads passes between none and some, and the host told, at
// most 4 times a second while only the bytes change.
void dl_update(const std::shared_ptr<DlRec>& d) {
    if (d->ended || !d->op || d->whole_at) return;
    INT64 got = 0, total = 0;
    d->op->get_BytesReceived(&got);
    d->op->get_TotalBytesToReceive(&total);
    d->received = got > d->on_disk ? got : d->on_disk;
    d->total = total < 0 ? 0 : total;
    int32_t before = d->state;
    d->state = dl_state_of(d->op.Get());
    if (!dl_cut_off(d->op.Get())) d->broken = false;
    if (d->broken) d->state = DL_INTERRUPTED;
    if (d->blind_paused) d->state = DL_PAUSED;
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON why = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    d->op->get_InterruptReason(&why);
    d->why = why;
    if (d->state == DL_INTERRUPTED && !d->broken && !dl_resumable(*d)) {
        d->lost = why >= COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED && why <= COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_FAILED;
        d->op->Cancel();
        dl_fail(d);
        return;
    }
    if ((d->stalled || d->no_view || d->lost) && d->state == DL_CANCELLED) d->state = DL_FAILED;
    if (d->state == DL_COMPLETE) {
        dl_whole(d);
        return;
    }
    bool live = d->state <= DL_INTERRUPTED;
    dl_set_live(d, live);
    if (!live) {
        dl_end(d);
        return;
    }
    dl_watch_lost(d);
    // All its bytes are in and it is not done. A held file waits for the browser's own check,
    // and the row offers Review after 2 s; any other has nothing to wait for, and one that sits
    // there is cancelled after 30 s rather than left at 100 % for good.
    if (d->state == DL_IN_PROGRESS && d->total > 0 && d->received >= d->total && !d->review && !d->review_timer) {
        std::weak_ptr<DlRec> w = d;
        d->review_timer = set_timer(d->held ? DL_REVIEW_MS : DL_STALL_MS, [w] {
            auto s = w.lock();
            if (!s) return;
            s->review_timer = 0;
            if (s->ended || s->state != DL_IN_PROGRESS || s->total <= 0 || s->received < s->total) return;
            if (!s->held) {
                dl_stop(s, true);
                return;
            }
            s->review = true;
            // An agent's file has nobody to press Review: the window opens by itself where a
            // user can see it, and the download fails where none can.
            if (s->agent && !dl_open_review(s)) {
                dl_stop(s, false);
                return;
            }
            dl_send(s);
        });
    }
    if (d->state != before || GetTickCount64() - d->sent_at >= DL_PROGRESS_MS) dl_send(d);
}

// Whether no program has the file open.
bool file_free(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() != ERROR_SHARING_VIOLATION;
    CloseHandle(h);
    return true;
}

// Deletes a part nobody needs any more. An engine that is just ending, or a virus scanner, may hold it for a moment, so it is
// tried again until then. A download that has the name by now keeps its file.
void drop_left(const std::wstring& file, ULONGLONG until) {
    if (file_free(file) && (DeleteFileW(file.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)) return;
    if (GetTickCount64() >= until) return;
    set_timer(DL_NAME_TRY_MS, [file, until] {
        if (!name_awaited(file)) drop_left(file, until);
    });
}

// The part of a download the engine had given up on and the user then cancelled: the engine keeps it, so it goes here.
void dl_drop_part(const DlRec& d) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const std::wstring& file = dl_disk(d);
    if (file.empty() || !regular_file(file) || !GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a)) return;
    int64_t size = (static_cast<int64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
    if (d.total > 0 && size >= d.total) return;
    drop_left(file, GetTickCount64() + DL_NAME_MS);
}

// Follows a download by its file: one the engine had ended and that was resumed goes on, but none of its
// operations hears of it again. The engine holds the file open until it is done with it: then the file is
// whole, or the connection broke once more and the row waits for Resume (which the engine reports).
void dl_look(const std::shared_ptr<DlRec>& d) {
    std::weak_ptr<DlRec> w = d;
    kill_timer(d->look_timer);
    d->look_timer = set_timer(DL_LOOK_MS, [w] {
        auto s = w.lock();
        if (!s) return;
        s->look_timer = 0;
        if (s->ended || !s->blind) return;
        WIN32_FILE_ATTRIBUTE_DATA a{};
        int64_t size = GetFileAttributesExW(dl_disk(*s).c_str(), GetFileExInfoStandard, &a)
                           ? (static_cast<int64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow : 0;
        s->still = !s->blind_paused && size == s->on_disk && file_free(dl_disk(*s)) ? s->still + 1 : 0;
        s->on_disk = size;
        if (s->still < 2) {
            dl_update(s);
            dl_look(s);
            return;
        }
        s->still = 0;
        s->blind = false;
        if (size < s->total) {
            s->broken = true;
            dl_update(s);
            return;
        }
        s->received = size;
        dl_whole(s);
    });
}

bool dl_hook(const std::shared_ptr<DlRec>& d) {
    std::weak_ptr<DlRec> w = d;
    d->has_state = SUCCEEDED(d->op->add_StateChanged(
        Callback<ICoreWebView2StateChangedEventHandler>(
            [w](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
                if (auto s = w.lock()) dl_update(s);
                return S_OK;
            }).Get(),
        &d->state_token));
    d->has_bytes = SUCCEEDED(d->op->add_BytesReceivedChanged(
        Callback<ICoreWebView2BytesReceivedChangedEventHandler>(
            [w](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
                if (auto s = w.lock()) dl_update(s);
                return S_OK;
            }).Get(),
        &d->bytes_token));
    return d->has_state;
}

// A download that lost its connection starts again under a new operation, with the same
// address; it is still this row.
std::shared_ptr<DlRec> dl_find_resumed(const std::wstring& uri, bool priv) {
    for (auto& kv : downloads_live) {
        auto& d = kv.second;
        if (d->priv != priv || d->agent || d->url != uri || (d->state != DL_IN_PROGRESS && !d->broken)) continue;
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
        if (SUCCEEDED(d->op->get_InterruptReason(&r)) && r != COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE) return d;
    }
    return nullptr;
}

bool view_private(ICoreWebView2* web) {
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    BOOL on = FALSE;
    return SUCCEEDED(web->QueryInterface(IID_PPV_ARGS(&web13))) && SUCCEEDED(web13->get_Profile(&profile)) &&
           SUCCEEDED(profile->get_IsInPrivateModeEnabled(&on)) && on;
}

// The profile saves its downloads in the downloads folder, so the name the browser suggests is
// already there and already unique.
void set_profile_folder(ICoreWebView2* web) {
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    std::wstring dir = dl_folder();
    if (!dir.empty() && SUCCEEDED(web->QueryInterface(IID_PPV_ARGS(&web13))) && SUCCEEDED(web13->get_Profile(&profile))) {
        profile->put_DefaultDownloadFolderPath(dir.c_str());
    }
}

// A download goodnet keeps (a normal or private page's): the file goes to the downloads
// folder under a name made safe, the browser's own window stays closed, and a type its own check
// holds back is left to that check. target is the path chosen. False when it was cancelled.
bool dl_route(ICoreWebView2DownloadStartingEventArgs* args, std::wstring& target, bool& held) {
    LPWSTR raw = nullptr;
    if (FAILED(args->get_ResultFilePath(&raw)) || !raw) {
        CoTaskMemFree(raw);
        args->put_Cancel(TRUE);
        return false;
    }
    std::wstring suggested = raw;
    CoTaskMemFree(raw);
    std::wstring dir = dl_folder();
    size_t cut = suggested.find_last_of(L"\\/");
    std::wstring from = cut == std::wstring::npos ? std::wstring() : suggested.substr(0, cut);
    while (from.size() > 3 && (from.back() == L'\\' || from.back() == L'/')) from.pop_back();
    std::wstring name = plain_file_name(suggested);
    std::wstring fit = fit_name(dir, name);
    if (fit.empty()) {
        args->put_Cancel(TRUE);
        return false;
    }
    held = risky_name(fit);
    bool here = _wcsicmp(from.c_str(), dir.c_str()) == 0;
    if (here && fit == name && !name_taken(suggested)) {
        target = suggested;
    } else if (!unique_target(dir, here ? unnumbered(dir, fit) : fit, target)) {
        args->put_Cancel(TRUE);
        return false;
    }
    args->put_Handled(held ? FALSE : TRUE);
    return true;
}

// The address a download that starts comes from; "" when the engine does not say.
std::wstring download_address(ICoreWebView2DownloadStartingEventArgs* args) {
    ComPtr<ICoreWebView2DownloadOperation> op;
    LPWSTR raw = nullptr;
    std::wstring uri;
    if (SUCCEEDED(args->get_DownloadOperation(&op)) && op && SUCCEEDED(op->get_Uri(&raw)) && raw) uri = raw;
    CoTaskMemFree(raw);
    return uri;
}

void answer_ask(int32_t id, const std::wstring* chosen);

// Asks the host where a download is saved: the engine's suggested name goes with the question, and
// the window the view sits in is where the dialog opens. The browser's own window stays shut
// (Handled), and the download waits, its event deferred, until the answer. The question is shown
// from the message loop, as the download rows are. An automatic download is the origin's ask (see
// auto_asks), unless leader is set: then it waits for that ask's answer instead, and is not shown.
// waits is the deferral of a download that waited already (see HeldDownload): the engine gives only one, so
// it is taken from there.
void ask_download(wv_view* v, ICoreWebView2* web, ICoreWebView2DownloadStartingEventArgs* args,
                  const std::shared_ptr<Origin>& hidden, bool priv, bool automatic, const std::wstring& origin,
                  int32_t leader = 0, ComPtr<ICoreWebView2Deferral>* waits = nullptr) {
    ComPtr<ICoreWebView2Deferral> deferral;
    if (waits) deferral.Swap(*waits);
    LPWSTR raw = nullptr;
    if ((!deferral && FAILED(args->GetDeferral(&deferral))) || FAILED(args->get_ResultFilePath(&raw)) || !raw) {
        CoTaskMemFree(raw);
        args->put_Cancel(TRUE);
        if (waits) waits->Swap(deferral);
        return;
    }
    std::wstring name = plain_file_name(raw);
    CoTaskMemFree(raw);
    if (leader && download_asks.find(leader) == download_asks.end()) {
        args->put_Cancel(TRUE);
        if (waits) waits->Swap(deferral);
        return;
    }
    args->put_Handled(TRUE);
    auto rec = std::make_shared<AskRec>();
    rec->id = ++last_ask;
    rec->args = args;
    rec->deferral = deferral;
    rec->web = web;
    rec->v = v;
    rec->hidden = v ? v->origin : hidden;
    rec->priv = priv;
    rec->automatic = automatic;
    rec->origin = origin;
    rec->name = name;
    rec->owner = view_owner(v);
    download_asks[rec->id] = rec;
    if (leader) {
        download_asks[leader]->followers.push_back(rec->id);
        return;
    }
    if (automatic) {
        AutoAsk a;
        a.at = unix_ms();
        a.leader = rec->id;
        auto_asks[origin] = a;
    }
    int32_t id = rec->id;
    int64_t owner = rec->owner;
    post([id, name, owner] {
        if (download_ask_fn && download_asking) {
            download_ask_fn(download_ask_user, id, reinterpret_cast<const uint16_t*>(name.c_str()), owner);
            return;
        }
        // Turned off before the question came up: the file is saved as the browser would save it.
        std::wstring keep;
        answer_ask(id, &keep);
    });
}

// The page's last click, 0 when the document shown has had none.
ULONGLONG page_click(const wv_view* v) {
    return v->click_at >= v->committed_at ? v->click_at : 0;
}

// The downloads the page starts are counted anew.
void count_downloads_anew(wv_view* v) {
    v->auto_gesture = v->click_at;
    v->auto_count = 0;
}

// The user goes to a page by goodnet's own means (an address, Reload, Back).
void user_goes(wv_view* v) {
    count_downloads_anew(v);
    v->kept = false;
}

// Whether a download the page starts is one more than it may start for one click. Then it is dealt with
// here: it waits, its event deferred, for the user's say about more downloads (asked as a permission
// of the page, once), and is refused after a no. The engine itself asks only before the second download
// of a page, and lets every other through once it had a yes.
bool more_downloads(wv_view* v, ICoreWebView2* web, ICoreWebView2DownloadStartingEventArgs* args) {
    if (v->agent_filter || v->auto_say == wv_view::AutoSay::Yes) return false;
    // One that comes back after a lost connection is not another one.
    if (dl_find_resumed(strip_userinfo(download_address(args)), view_private(web) || !v->crash_dir.empty())) return false;
    // Only a click counts anew, never a new document: a page can load itself again as often as it likes.
    if (v->auto_gesture != v->click_at) count_downloads_anew(v);
    if (++v->auto_count <= AUTO_DOWNLOADS) return false;
    HeldDownload h;
    h.args = args;
    if (v->closing || v->auto_say == wv_view::AutoSay::No || v->auto_held.size() >= HELD_DOWNLOADS ||
        FAILED(args->GetDeferral(&h.deferral))) {
        args->put_Cancel(TRUE);
        return true;
    }
    args->put_Handled(TRUE);
    v->auto_held.push_back(h);
    if (v->auto_say == wv_view::AutoSay::Asked) return true;
    v->auto_say = wv_view::AutoSay::Asked;
    int32_t id = ++v->last_permission;
    HeldPermission q;
    q.kind = COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS;
    v->permissions.emplace(id, q);
    LPWSTR page = nullptr;
    web->get_Source(&page);
    if (!send_later_text(v, WV_EVENT_PERMISSION, id, page ? page : L"")) cancel_permissions(v);
    CoTaskMemFree(page);
    return true;
}

// The ID of the extension that the button of a Chrome Web Store page has the engine download; "" for any other download.
// The engine asks its update service for the package, by an address Edge's makers have taken out of it
// ("permanently-removed.invalid"), so that download can only fail.
std::wstring store_package(const std::wstring& page, const std::wstring& url) {
    if (page.rfind(L"https://chromewebstore.google.com/", 0) != 0 && page.rfind(L"https://chrome.google.com/webstore", 0) != 0) return std::wstring();
    std::wstring rest = url.substr(origin_part(url).size());
    if (rest.rfind(L"/service/update2/crx?", 0) != 0) return std::wstring();
    const size_t length = 32;
    size_t at = rest.find(L"id%3D");
    if (at == std::wstring::npos || at + 5 + length > rest.size()) return std::wstring();
    std::wstring id = rest.substr(at + 5, length);
    for (wchar_t c : id) if (c < L'a' || c > L'p') return std::wstring();
    return id;
}

// The download of a page starts. v is the view it started in, null for the hidden one that
// retries (see wv_downloads_retry), whose origin is given. A download goodnet cannot follow is
// cancelled here, so nothing runs that goodnet does not know of. asked: the host answered where
// the file goes (chosen; empty for the browser's own choice), see answer_ask; asked_priv is whether
// it was private when it was asked. waits: its deferral, when it waited already; taken when it waits on.
void download_started(wv_view* v, ICoreWebView2* web, ICoreWebView2DownloadStartingEventArgs* args,
                      const std::shared_ptr<Origin>& hidden = nullptr, bool asked = false,
                      const std::wstring& chosen = std::wstring(), bool asked_priv = false,
                      ComPtr<ICoreWebView2Deferral>* waits = nullptr) {
    ComPtr<ICoreWebView2DownloadOperation> op;
    if (FAILED(args->get_DownloadOperation(&op)) || !op) {
        args->put_Cancel(TRUE);
        return;
    }
    LPWSTR raw = nullptr;
    std::wstring uri;
    if (SUCCEEDED(op->get_Uri(&raw)) && raw) uri = raw;
    CoTaskMemFree(raw);
    raw = nullptr;
    bool agent = v && v->agent_filter;
    // An agent's download starts from an address its rules allow (a document's own blob: and
    // data: addresses are the page's, as in a frame).
    if (agent && (uri.empty() || !agent_url_ok(uri, v->agent_local, true))) {
        args->put_Cancel(TRUE);
        return;
    }
    // What is kept of the address has no user name or password.
    std::wstring clean = strip_userinfo(uri);
    std::wstring origin = origin_part(clean);
    // A download that was asked about keeps what was read when it was asked.
    bool priv = asked ? asked_priv : (!agent && (view_private(web) || (v && !v->crash_dir.empty())));
    std::shared_ptr<DlRec> resumed = agent ? nullptr : dl_find_resumed(clean, priv);
    std::wstring pick = chosen;
    // Not an agent's, not one that comes back, and the user is asked where it goes: it waits. The
    // hidden view that retries never asks. A download no click started asks once per origin a
    // minute; the ones that come meanwhile follow that answer's folder.
    if (!asked && v && !agent && !resumed && download_asking && download_ask_fn) {
        bool user = v->click_at && GetTickCount64() - v->click_at <= USER_DOWNLOAD_MS;
        if (user) {
            ask_download(v, web, args, hidden, priv, false, origin, 0, waits);
            return;
        }
        auto it = auto_asks.find(origin);
        if (it != auto_asks.end() && unix_ms() - it->second.at < ASK_EVERY_MS) {
            const AutoAsk& a = it->second;
            if (!a.answered) {
                ask_download(v, web, args, hidden, priv, true, origin, a.leader, waits);
                return;
            }
            if (a.cancelled) {
                args->put_Cancel(TRUE);
                return;
            }
            if (!a.folder.empty()) {
                LPWSTR raw = nullptr;
                bool got = SUCCEEDED(args->get_ResultFilePath(&raw)) && raw;
                std::wstring name = got ? plain_file_name(raw) : std::wstring();
                CoTaskMemFree(raw);
                std::wstring target;
                if (!got || !follow_target(a.folder, name, target)) {
                    args->put_Cancel(TRUE);
                    return;
                }
                pick = target;
                asked = true;
            }
        } else {
            ask_download(v, web, args, hidden, priv, true, origin, 0, waits);
            return;
        }
    }
    std::wstring path, part;
    bool held = false, replace = false;
    if (resumed) {
        path = resumed->path;
        held = resumed->held;
        args->put_ResultFilePath(dl_disk(*resumed).c_str());
        args->put_Handled(held ? FALSE : TRUE);
    } else if (agent) {
        if (!route_download(v, args, path, held)) return;
    } else if (asked && !pick.empty()) {
        path = pick;
        held = risky_name(plain_file_name(path));
        replace = file_there(path);
        args->put_Handled(held ? FALSE : TRUE);
    } else if (!dl_route(args, path, held)) {
        return;
    }
    if (!resumed) {
        part = part_of(path);
        if (FAILED(args->put_ResultFilePath((part.empty() ? path : part).c_str()))) {
            args->put_Cancel(TRUE);
            return;
        }
    }
    if (v && v->closing) {
        args->put_Cancel(TRUE);
        return;
    }
    if (resumed) {
        resumed->blind = resumed->same_op;
        resumed->blind_paused = false;
        resumed->same_op = false;
        resumed->on_disk = 0;
        dl_unhook(resumed);
        resumed->op = op;
        resumed->review = false;
        INT64 from = 0;
        op->get_BytesReceived(&from);
        resumed->no_further = from > resumed->furthest ? 0 : resumed->no_further + 1;
        if (from > resumed->furthest) resumed->furthest = from;
        if (!dl_hook(resumed)) {
            args->put_Cancel(TRUE);
            dl_fail(resumed);
            return;
        }
        dl_update(resumed);
        if (resumed->blind) dl_look(resumed);
        return;
    }
    auto d = std::make_shared<DlRec>();
    d->handle = ++last_download;
    d->op = op;
    d->web = web;
    d->v = v;
    d->origin = v ? v->origin : hidden;
    d->priv = priv;
    d->agent = agent;
    d->held = held;
    if (v) d->from_view = v->popup_of ? v->popup_of : static_cast<uint64_t>(reinterpret_cast<uintptr_t>(v));
    d->url = clean;
    d->path = path;
    d->part = part;
    d->replace = replace;
    d->start_ms = unix_ms();
    if (SUCCEEDED(op->get_MimeType(&raw)) && raw) d->mime = raw;
    CoTaskMemFree(raw);
    raw = nullptr;
    if (!priv && !agent && SUCCEEDED(web->get_Source(&raw)) && raw) d->referrer = strip_userinfo(raw);
    CoTaskMemFree(raw);
    if (!dl_hook(d)) {
        args->put_Cancel(TRUE);
        return;
    }
    downloads_live[d->handle] = d;
    if (v) v->download_ops.push_back(d);
    dl_update(d);
}

// The host's answer to an ask: chosen is the file the download is saved to, empty for the
// browser's own choice, and null to cancel. The download then starts (or ends), and its
// event is let go.
// A download that followed an ask (see ask_download) takes that ask's answer: the folder of the file
// chosen under its own name, the browser's own choice, or a cancel.
void answer_follower(int32_t id, const std::wstring* chosen) {
    auto it = download_asks.find(id);
    if (it == download_asks.end()) return;
    auto rec = it->second;
    download_asks.erase(it);
    std::wstring target;
    if (!chosen) {
        rec->args->put_Cancel(TRUE);
    } else if (chosen->empty()) {
        download_started(rec->v, rec->web.Get(), rec->args.Get(), rec->hidden, true, std::wstring(), rec->priv);
    } else if (!follow_target(folder_part(*chosen), rec->name, target)) {
        rec->args->put_Cancel(TRUE);
    } else {
        download_started(rec->v, rec->web.Get(), rec->args.Get(), rec->hidden, true, target, rec->priv);
    }
    rec->deferral->Complete();
}

void answer_ask(int32_t id, const std::wstring* chosen) {
    auto it = download_asks.find(id);
    if (it == download_asks.end()) return;
    auto rec = it->second;
    download_asks.erase(it);
    if (rec->automatic) {
        auto a = auto_asks.find(rec->origin);
        if (a != auto_asks.end() && a->second.leader == id) {
            a->second.answered = true;
            a->second.cancelled = !chosen;
            a->second.folder = chosen ? folder_part(*chosen) : std::wstring();
        }
    }
    if (!chosen) {
        rec->args->put_Cancel(TRUE);
    } else {
        download_started(rec->v, rec->web.Get(), rec->args.Get(), rec->hidden, true, *chosen, rec->priv);
    }
    rec->deferral->Complete();
    for (int32_t f : rec->followers) answer_follower(f, chosen);
}

HWND make_hold_window();

// Keeps the view, hidden and empty, until its downloads end.
void park_view(wv_view* v) {
    auto o = v->origin;
    o->parked = true;
    o->orphans = v->orphans;
    v->orphans.clear();
    v->web->Navigate(L"about:blank");
    if (!park_window) park_window = make_hold_window();
    if (park_window) v->controller->put_ParentWindow(park_window);
    v->controller->put_IsVisible(FALSE);
    parked_views.push_back(o);
}

// The browser of the environment is gone, or the environment is released: its downloads are
// over, and the views kept for them go.
void drop_env_downloads(const std::shared_ptr<bool>& alive) {
    std::vector<std::shared_ptr<DlRec>> mine;
    for (auto& kv : downloads_live) {
        if (kv.second->origin && kv.second->origin->env_alive == alive) mine.push_back(kv.second);
    }
    for (auto& d : mine) {
        dl_fail(d);
        // Nobody else takes away what the engine had of it.
        if (d->state == DL_FAILED && !d->part.empty()) drop_left(d->part, GetTickCount64() + DL_NAME_MS);
    }
    std::vector<std::shared_ptr<Origin>> views = parked_views;
    for (auto& o : views) {
        if (o->env_alive == alive) close_origin(o);
    }
}

// The browser's own download window opened: it stays shut, unless a file waits in it for the
// browser's own check, which is answered there.
bool dl_window_wanted() {
    for (auto& kv : downloads_live) {
        if (kv.second->held && kv.second->review) return true;
    }
    return false;
}


// Whether the frame is still one of the view's (a frame that went is let go of).
bool frame_held(wv_view* v, FrameHook* h) {
    for (auto& f : v->frames) {
        if (f.get() == h) return true;
    }
    return false;
}

const wchar_t KEY_PREFIX[] = L"goodnet-key:";
// A verdict is awaited this long after the press; the host's own deadline is far shorter.
const ULONGLONG KEY_WAIT_MS = 500;
// The same for Ctrl+S: a page that saves with it may be busy just then.
const ULONGLONG SAVE_WAIT_MS = 1500;
// More letters than this in a second are not the script's.
const int32_t KEY_PER_SECOND = 20;

// A report "goodnet-key:<key nonce>:<letter>": the key script's own nonce (not the click
// and device scripts') and one of U, H, S, nothing else. It counts only while a Ctrl+K press
// seen in the accelerator handler is unanswered, once per press; a page's own message (no
// nonce) or a letter with no press is dropped. The letter carries no press id: it attaches
// to the single press pending when it arrives, and the first letter ends that press. A
// late letter of an older press (a page busy through two presses of the user) could answer
// the newer one, and then only decides whether the bar opens for that one press; one that
// comes after the deadline or more than KEY_WAIT_MS after its press finds nothing pending
// or is dropped, and a navigation ends the press too.
void key_reported(wv_view* v, const wchar_t* s) {
    size_t n = wcslen(KEY_PREFIX);
    if (v->key_nonce.empty() || wcsncmp(s, KEY_PREFIX, n) != 0) return;
    s += n;
    if (wcsncmp(s, v->key_nonce.c_str(), v->key_nonce.size()) != 0 || s[v->key_nonce.size()] != L':') return;
    const wchar_t* r = s + v->key_nonce.size() + 1;
    if (!r[0] || r[1]) return;
    if (r[0] != L'U' && r[0] != L'H' && r[0] != L'S') return;
    ULONGLONG now = GetTickCount64();
    if (now - v->key_second >= 1000) {
        v->key_second = now;
        v->key_count = 0;
    }
    if (++v->key_count > KEY_PER_SECOND) return;
    if (!v->key_pending) return;
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    int64_t us = (t.QuadPart - v->key_press_at) * 1000000 / f.QuadPart;
    if (us > static_cast<int64_t>(v->key_save ? SAVE_WAIT_MS : KEY_WAIT_MS) * 1000) {
        v->key_pending = false;
        return;
    }
    v->key_pending = false;
    v->key_us = us;
    send_later(v, WV_EVENT_KEY_VERDICT, (v->key_press << 8) | static_cast<int32_t>(r[0]));
}

// Ctrl alone with K or S, or F1 alone, first press: the key goes on to the page, which answers in
// key_script. The host hears of the press at once, with whether the view has a document to
// ask. That is nav_open (false from the navigation's end to the next one's start), not a
// "hello" the script would post for each document: while a navigation is open there is no
// document to answer, as with a hello, and no extra message goes through the page's reach
// (the letter stays the only one). A document that has no script (a viewer, an error page)
// counts as a document too, so its press waits the full deadline instead of opening at once.
void key_pressed(wv_view* v, UINT vk) {
    v->key_press = (v->key_press + 1) & 0x7FFFFF;
    v->key_pending = true;
    v->key_save = vk == 'S';
    v->key_us = 0;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    v->key_press_at = t.QuadPart;
    send_later(v, WV_EVENT_KEY_PRESS, (vk == VK_F1 ? WV_KEY_F1 : vk == 'S' ? WV_KEY_S : 0) | (v->key_press << 1) | (v->nav_open ? 0 : 1));
}

void top_reported(wv_view* v, const wchar_t* s, FrameHook* from);
void watch_reported(wv_view* v, const wchar_t* s);

void hook_frame(wv_view* v, ICoreWebView2Frame* frame) {
    auto hook = std::make_shared<FrameHook>();
    hook->frame = frame;
    FrameHook* h = hook.get();
    ComPtr<ICoreWebView2Frame2> frame2;
    if (SUCCEEDED(hook->frame.As(&frame2))) {
        hook->has_nav = SUCCEEDED(frame2->add_NavigationStarting(
            Callback<ICoreWebView2FrameNavigationStartingEventHandler>(
                [v](ICoreWebView2Frame*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
                    if (!v->closing) frame_navigating(v);
                    return S_OK;
                }).Get(),
            &hook->nav));
    }
    if (frame2) {
        hook->has_message = SUCCEEDED(frame2->add_WebMessageReceived(
            Callback<ICoreWebView2FrameWebMessageReceivedEventHandler>(
                [v, h](ICoreWebView2Frame*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                    LPWSTR s = nullptr;
                    if (!v->closing && frame_held(v, h) && SUCCEEDED(args->TryGetWebMessageAsString(&s)) && s) {
                        busy_reported(v, s, h);
                        names_reported(v, s, h, args);
                        watch_reported(v, s);
                        top_reported(v, s, h);
                        key_reported(v, s);
                    }
                    if (!v->closing && frame_held(v, h)) content_reported(v, args, false);
                    CoTaskMemFree(s);
                    return S_OK;
                }).Get(),
            &hook->message));
        // The frame's next document commits: a picture of the one before is gone with it, and
        // so are its permission requests.
        hook->has_content = SUCCEEDED(frame2->add_ContentLoading(
            Callback<ICoreWebView2FrameContentLoadingEventHandler>(
                [v, h](ICoreWebView2Frame*, ICoreWebView2ContentLoadingEventArgs*) -> HRESULT {
                    if (!v->closing && frame_held(v, h)) {
                        frame_pip_gone(v, h);
                        cancel_frame_permissions(v, h);
                        h->top_w = h->top_h = 0;
                    }
                    return S_OK;
                }).Get(),
            &hook->content));
    }
    // The view's own event follows this one for the same request, and holds it.
    ComPtr<ICoreWebView2Frame3> frame3;
    if (SUCCEEDED(hook->frame.As(&frame3))) {
        hook->has_permission = SUCCEEDED(frame3->add_PermissionRequested(
            Callback<ICoreWebView2FramePermissionRequestedEventHandler>(
                [v, h](ICoreWebView2Frame*, ICoreWebView2PermissionRequestedEventArgs2*) -> HRESULT {
                    if (!v->closing) v->asking_frame = h;
                    return S_OK;
                }).Get(),
            &hook->permission));
    }
    hook->has_destroyed = SUCCEEDED(hook->frame->add_Destroyed(
        Callback<ICoreWebView2FrameDestroyedEventHandler>(
            [v, h](ICoreWebView2Frame*, IUnknown*) -> HRESULT {
                if (v->closing) return S_OK;
                frame_gone(v);
                cancel_frame_permissions(v, h);
                if (v->asking_frame == h) v->asking_frame = nullptr;
                for (size_t i = 0; i < v->frames.size(); i++) {
                    if (v->frames[i].get() == h) {
                        frame_pip_gone(v, h);
                        // Let go of the frame once its own event is over.
                        std::shared_ptr<FrameHook> keep = v->frames[i];
                        v->frames.erase(v->frames.begin() + i);
                        post([keep] {});
                        break;
                    }
                }
                return S_OK;
            }).Get(),
        &hook->destroyed));
    ComPtr<ICoreWebView2Frame7> frame7;
    if (SUCCEEDED(hook->frame.As(&frame7))) {
        hook->has_child = SUCCEEDED(frame7->add_FrameCreated(
            Callback<ICoreWebView2FrameChildFrameCreatedEventHandler>(
                [v](ICoreWebView2Frame*, ICoreWebView2FrameCreatedEventArgs* args) -> HRESULT {
                    ComPtr<ICoreWebView2Frame> child;
                    if (!v->closing && SUCCEEDED(args->get_Frame(&child)) && child) hook_frame(v, child.Get());
                    return S_OK;
                }).Get(),
            &hook->child));
    }
    v->frames.push_back(hook);
}

// ---- Agent mode: the address rules of an agent's pages ----

bool all_digits(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (c < L'0' || c > L'9') return false;
    return true;
}

// One part of an IPv4 address as the URL standard reads it: decimal, 0x hex or 0 octal.
bool ipv4_part(const std::wstring& s, uint64_t* out) {
    if (s.empty()) return false;
    int base = 10;
    size_t i = 0;
    if (s.size() >= 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X')) {
        base = 16;
        i = 2;
    } else if (s.size() >= 2 && s[0] == L'0') {
        base = 8;
        i = 1;
    }
    uint64_t n = 0;
    if (i == s.size()) {
        *out = 0;
        return true;
    }
    for (; i < s.size(); i++) {
        int d;
        wchar_t c = s[i];
        if (c >= L'0' && c <= L'9') d = c - L'0';
        else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
        else return false;
        if (d >= base) return false;
        n = n * base + d;
        if (n > 0xFFFFFFFFull) return false;
    }
    *out = n;
    return true;
}

// Reads a host that ends in a number as an IPv4 address the way a browser does ("127.1",
// "0x7f.1", "2130706433").
HostKind ipv4_kind(const std::wstring& host) {
    std::vector<std::wstring> parts;
    size_t from = 0;
    for (;;) {
        size_t dot = host.find(L'.', from);
        if (dot == std::wstring::npos) {
            parts.push_back(host.substr(from));
            break;
        }
        parts.push_back(host.substr(from, dot - from));
        from = dot + 1;
    }
    if (parts.size() > 1 && parts.back().empty()) parts.pop_back();
    if (parts.empty() || parts.size() > 4) return HostKind::Invalid;
    uint64_t nums[4];
    for (size_t i = 0; i < parts.size(); i++) {
        if (!ipv4_part(parts[i], &nums[i])) return HostKind::Invalid;
    }
    uint64_t addr = 0;
    size_t n = parts.size();
    for (size_t i = 0; i + 1 < n; i++) {
        if (nums[i] > 255) return HostKind::Invalid;
        addr |= nums[i] << (24 - 8 * i);
    }
    uint64_t room = 1ull << (8 * (5 - n));
    if (nums[n - 1] >= room) return HostKind::Invalid;
    addr |= nums[n - 1];
    return ipv4_local(static_cast<uint32_t>(addr)) ? HostKind::Local : HostKind::Public;
}

bool numeric_tail(const std::wstring& host) {
    std::wstring h = host;
    if (!h.empty() && h.back() == L'.') h.pop_back();
    size_t dot = h.rfind(L'.');
    std::wstring last = dot == std::wstring::npos ? h : h.substr(dot + 1);
    if (all_digits(last)) return true;
    return last.size() >= 2 && last[0] == L'0' && (last[1] == L'x' || last[1] == L'X');
}

// An IPv6 literal (without brackets): loopback, unspecified, unique-local, link-local, and
// IPv4 addresses carried in it are local when the IPv4 address is.
HostKind ipv6_kind(const std::wstring& host) {
    std::vector<uint16_t> head, tail;
    std::vector<uint16_t>* cur = &head;
    bool gap = false;
    size_t i = 0;
    if (host.empty()) return HostKind::Invalid;
    if (host.compare(0, 2, L"::") == 0) {
        gap = true;
        cur = &tail;
        i = 2;
    } else if (host[0] == L':') {
        return HostKind::Invalid;
    }
    while (i < host.size()) {
        size_t end = host.find(L':', i);
        std::wstring group = host.substr(i, end == std::wstring::npos ? std::wstring::npos : end - i);
        if (group.find(L'.') != std::wstring::npos) {
            if (end != std::wstring::npos) return HostKind::Invalid;
            uint32_t a = 0;
            std::vector<std::wstring> p;
            size_t f = 0;
            for (;;) {
                size_t d = group.find(L'.', f);
                p.push_back(group.substr(f, d == std::wstring::npos ? std::wstring::npos : d - f));
                if (d == std::wstring::npos) break;
                f = d + 1;
            }
            if (p.size() != 4) return HostKind::Invalid;
            for (auto& q : p) {
                if (!all_digits(q) || q.size() > 3 || (q.size() > 1 && q[0] == L'0')) return HostKind::Invalid;
                int v = _wtoi(q.c_str());
                if (v > 255) return HostKind::Invalid;
                a = (a << 8) | static_cast<uint32_t>(v);
            }
            cur->push_back(static_cast<uint16_t>(a >> 16));
            cur->push_back(static_cast<uint16_t>(a & 0xFFFF));
            break;
        }
        if (group.empty() || group.size() > 4) return HostKind::Invalid;
        uint32_t g = 0;
        for (wchar_t c : group) {
            int d;
            if (c >= L'0' && c <= L'9') d = c - L'0';
            else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
            else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
            else return HostKind::Invalid;
            g = g * 16 + d;
        }
        cur->push_back(static_cast<uint16_t>(g));
        if (end == std::wstring::npos) break;
        i = end + 1;
        if (i < host.size() && host[i] == L':') {
            if (gap) return HostKind::Invalid;
            gap = true;
            cur = &tail;
            i++;
        } else if (i == host.size()) {
            return HostKind::Invalid;
        }
    }
    size_t have = head.size() + tail.size();
    if (have > 8 || (!gap && have != 8) || (gap && have == 8)) return HostKind::Invalid;
    uint16_t g[8] = {};
    for (size_t k = 0; k < head.size(); k++) g[k] = head[k];
    for (size_t k = 0; k < tail.size(); k++) g[8 - tail.size() + k] = tail[k];
    return ipv6_local(g) ? HostKind::Local : HostKind::Public;
}

bool ends_with(const std::wstring& s, const wchar_t* suffix) {
    size_t n = wcslen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Decodes %XX in a host; false when the result is not plain host characters.
bool decode_host(const std::wstring& in, std::wstring* out) {
    std::wstring r;
    for (size_t i = 0; i < in.size(); i++) {
        wchar_t c = in[i];
        if (c == L'%') {
            if (i + 2 >= in.size()) return false;
            auto hex = [](wchar_t h) { return h >= L'0' && h <= L'9' ? h - L'0' : h >= L'a' && h <= L'f' ? h - L'a' + 10 : h >= L'A' && h <= L'F' ? h - L'A' + 10 : -1; };
            int a = hex(in[i + 1]), b = hex(in[i + 2]);
            if (a < 0 || b < 0) return false;
            c = static_cast<wchar_t>(a * 16 + b);
            i += 2;
        }
        if (c <= 0x20 || c >= 0x7F || c == L'%' || c == L'/' || c == L'\\' || c == L'@' || c == L'?' || c == L'#') return false;
        r.push_back(c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c);
    }
    *out = r;
    return true;
}

}  // namespace

HostKind host_kind(const std::wstring& raw_host) {
    if (raw_host.empty()) return HostKind::Invalid;
    if (raw_host[0] == L'[') {
        if (raw_host.back() != L']') return HostKind::Invalid;
        std::wstring inner;
        std::wstring body = raw_host.substr(1, raw_host.size() - 2);
        for (wchar_t c : body) inner.push_back(c >= L'A' && c <= L'F' ? static_cast<wchar_t>(c + 32) : c);
        return ipv6_kind(inner);
    }
    std::wstring host;
    if (!decode_host(raw_host, &host)) return HostKind::Invalid;
    if (host.empty()) return HostKind::Invalid;
    if (numeric_tail(host)) return ipv4_kind(host);
    if (host.find(L':') != std::wstring::npos) return HostKind::Invalid;
    std::wstring bare = host;
    while (!bare.empty() && bare.back() == L'.') bare.pop_back();
    if (bare.empty()) return HostKind::Invalid;
    // A name with no dot is one of the user's own network (a printer, a router, a machine
    // by its short name); so are the names routers and networks give their own: .local,
    // .lan, .home.arpa, .internal and .localhost.
    if (bare.find(L'.') == std::wstring::npos) return HostKind::Local;
    if (ends_with(bare, L".localhost") || ends_with(bare, L".local") || ends_with(bare, L".lan") ||
        ends_with(bare, L".home.arpa") || ends_with(bare, L".internal")) return HostKind::Local;
    return HostKind::Public;
}

namespace {

// Whether an agent's page may go to this address: http and https (and about:blank for a
// page), a host that is not on this machine or its network unless allow_local. Judged on
// the text alone; what a name stands for is judged where the connection is made (agent_net.cpp).
// In a frame, the pages a document carries itself (about:,
// blob: and data:) pass too: they reach nothing.
bool agent_url_ok(const std::wstring& url, bool allow_local, bool frame) {
    if (url == L"about:blank") return true;
    size_t colon = url.find(L':');
    if (colon == std::wstring::npos || colon == 0) return false;
    std::wstring scheme;
    for (size_t i = 0; i < colon; i++) scheme.push_back(url[i] >= L'A' && url[i] <= L'Z' ? static_cast<wchar_t>(url[i] + 32) : url[i]);
    if (frame && (scheme == L"about" || scheme == L"blob" || scheme == L"data")) return true;
    if (scheme != L"http" && scheme != L"https") return false;
    if (url.compare(colon, 3, L"://") != 0) return false;
    size_t start = colon + 3;
    size_t end = url.find_first_of(L"/\\?#", start);
    std::wstring authority = url.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
    size_t at = authority.rfind(L'@');
    if (at != std::wstring::npos) authority = authority.substr(at + 1);
    std::wstring host;
    if (!authority.empty() && authority[0] == L'[') {
        size_t close = authority.find(L']');
        if (close == std::wstring::npos) return false;
        host = authority.substr(0, close + 1);
        std::wstring rest = authority.substr(close + 1);
        if (!rest.empty() && (rest[0] != L':' || !(rest.size() == 1 || all_digits(rest.substr(1))))) return false;
    } else {
        size_t port = authority.find(L':');
        host = port == std::wstring::npos ? authority : authority.substr(0, port);
        if (port != std::wstring::npos && port + 1 < authority.size() && !all_digits(authority.substr(port + 1))) return false;
    }
    switch (host_kind(host)) {
        case HostKind::Public: return true;
        case HostKind::Local: return allow_local;
        default: return false;
    }
}

// The "host:port" an address is asked at, as the proxy of an agent's browser names it.
std::wstring net_target(const std::wstring& url) {
    size_t colon = url.find(L"://");
    if (colon == std::wstring::npos) return L"";
    size_t start = colon + 3, end = (std::min)(url.find_first_of(L"/?#", start), url.size());
    std::wstring at = url.substr(start, end - start);
    size_t port = at.find(L':', at.empty() || at[0] != L'[' ? 0 : (std::min)(at.find(L']'), at.size()));
    if (port == std::wstring::npos) at += url.compare(0, colon, L"https") == 0 ? L":443" : L":80";
    return at;
}

// ---- Trimming an accessibility tree before it reaches the host ----

// A full tree is 0.7 MB for a medium page, and parsing it on the host's thread took 23 ms.
// What a snapshot needs is a fraction of it, so the shim keeps only that, in one pass over
// the bytes, without building a tree of its own.
bool json_ws(const char*& p, const char* e) {
    while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) p++;
    return p < e;
}

// p at the opening quote; the position after the closing one, or null.
const char* json_skip_string(const char* p, const char* e) {
    if (p >= e || *p != '"') return nullptr;
    for (p++; p < e; p++) {
        if (*p == '\\') p++;
        else if (*p == '"') return p + 1;
    }
    return nullptr;
}

// p at a value; the position after it, or null.
const char* json_skip_value(const char* p, const char* e) {
    if (!json_ws(p, e)) return nullptr;
    if (*p == '"') return json_skip_string(p, e);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        for (; p < e; p++) {
            char c = *p;
            if (c == '"') {
                p = json_skip_string(p, e);
                if (!p) return nullptr;
                p--;
            } else if (c == '{' || c == '[') {
                depth++;
            } else if (c == '}' || c == ']') {
                if (--depth == 0) return p + 1;
            }
        }
        return nullptr;
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p;
}

// Reads the next member of the object p is inside of (after "{" or ","): its key, and the
// start and end of its value. False at the end of the object (p is after "}") or on a fault.
struct JsonMember {
    const char* key;
    size_t key_len;
    const char* value;
    const char* end;
};

bool json_next(const char*& p, const char* e, JsonMember* m, bool* fault) {
    if (!json_ws(p, e)) {
        *fault = true;
        return false;
    }
    if (*p == '}') {
        p++;
        return false;
    }
    if (*p == ',') {
        p++;
        if (!json_ws(p, e)) {
            *fault = true;
            return false;
        }
    }
    const char* k = p;
    const char* after = json_skip_string(k, e);
    if (!after) {
        *fault = true;
        return false;
    }
    m->key = k + 1;
    m->key_len = static_cast<size_t>(after - k - 2);
    p = after;
    if (!json_ws(p, e) || *p != ':') {
        *fault = true;
        return false;
    }
    p++;
    json_ws(p, e);
    m->value = p;
    m->end = json_skip_value(p, e);
    if (!m->end) {
        *fault = true;
        return false;
    }
    p = m->end;
    return true;
}

bool json_is(const JsonMember& m, const char* name) {
    size_t n = strlen(name);
    return m.key_len == n && memcmp(m.key, name, n) == 0;
}

void append_raw(std::string* out, const JsonMember& m) {
    out->push_back('"');
    out->append(m.key, m.key_len);
    out->append("\":");
    out->append(m.value, static_cast<size_t>(m.end - m.value));
}

// {"type":..,"value":..,"sources":[..]} -> the value alone; null when it has none.
bool trim_ax_value(const JsonMember& v, std::string* out) {
    if (*v.value != '{') {
        out->append(v.value, static_cast<size_t>(v.end - v.value));
        return true;
    }
    const char* p = v.value + 1;
    bool fault = false;
    JsonMember m;
    bool found = false;
    while (json_next(p, v.end, &m, &fault)) {
        if (!json_is(m, "value")) continue;
        out->append(m.value, static_cast<size_t>(m.end - m.value));
        found = true;
    }
    if (!found) out->append("null");
    return !fault;
}

// The properties a snapshot reads: focusable, checked, disabled.
bool trim_ax_properties(const JsonMember& v, std::string* out) {
    out->append("\"properties\":[");
    const char* p = v.value;
    const char* e = v.end;
    if (p >= e || *p != '[') return false;
    p++;
    bool first = true;
    for (;;) {
        if (!json_ws(p, e)) return false;
        if (*p == ']') break;
        if (*p == ',') {
            p++;
            continue;
        }
        const char* item_end = json_skip_value(p, e);
        if (!item_end || *p != '{') return false;
        const char* q = p + 1;
        bool fault = false, keep = false;
        JsonMember m, value{};
        bool has_value = false;
        while (json_next(q, item_end, &m, &fault)) {
            if (json_is(m, "name")) {
                std::string name(m.value + 1, static_cast<size_t>(m.end - m.value - 2));
                keep = name == "focusable" || name == "checked" || name == "disabled";
            } else if (json_is(m, "value")) {
                value = m;
                has_value = true;
            }
        }
        if (fault) return false;
        if (keep && has_value) {
            if (!first) out->push_back(',');
            first = false;
            out->append("{\"name\":");
            const char* q2 = p + 1;
            JsonMember n;
            bool f2 = false;
            while (json_next(q2, item_end, &n, &f2)) {
                if (json_is(n, "name")) out->append(n.value, static_cast<size_t>(n.end - n.value));
            }
            out->append(",\"value\":");
            if (!trim_ax_value(value, out)) return false;
            out->push_back('}');
        }
        p = item_end;
    }
    out->push_back(']');
    return true;
}

bool trim_ax_node(const char* start, const char* end, std::string* out) {
    const char* p = start + 1;
    bool fault = false, first = true;
    JsonMember m;
    out->push_back('{');
    while (json_next(p, end, &m, &fault)) {
        bool plain = json_is(m, "nodeId") || json_is(m, "ignored") || json_is(m, "childIds") ||
                     json_is(m, "backendDOMNodeId") || json_is(m, "frameId");
        bool value = json_is(m, "role") || json_is(m, "name") || json_is(m, "value");
        bool props = json_is(m, "properties");
        if (!plain && !value && !props) continue;
        if (!first) out->push_back(',');
        first = false;
        if (plain) {
            append_raw(out, m);
        } else if (value) {
            out->push_back('"');
            out->append(m.key, m.key_len);
            out->append("\":");
            if (!trim_ax_value(m, out)) return false;
        } else if (!trim_ax_properties(m, out)) {
            return false;
        }
    }
    out->push_back('}');
    return !fault;
}

// The most nodes of a tree that are kept: a page with more has the rest left out, so one
// snapshot never costs the host's thread a tree of hundreds of thousands of nodes.
const int AX_NODE_CAP = 5000;

// {"nodes":[..]} -> the same with each node cut down to role, name, value (each as its plain
// value, not the {"type","value","sources"} object), backendDOMNodeId, childIds, nodeId,
// frameId, the ignored flag and the focusable, checked and disabled properties (name and plain
// value). False (and the text unchanged) when it is not that shape.
bool trim_ax_tree(std::string* json) {
    const char* p = json->data();
    const char* e = p + json->size();
    if (!json_ws(p, e) || *p != '{') return false;
    p++;
    JsonMember m;
    bool fault = false;
    while (json_next(p, e, &m, &fault)) {
        if (!json_is(m, "nodes")) continue;
        std::string out;
        out.reserve(json->size() / 3);
        out = "{\"nodes\":[";
        const char* q = m.value;
        if (q >= m.end || *q != '[') return false;
        q++;
        bool first = true;
        int kept = 0;
        for (;;) {
            if (!json_ws(q, m.end)) return false;
            if (*q == ']') break;
            if (*q == ',') {
                q++;
                continue;
            }
            if (kept >= AX_NODE_CAP) break;
            const char* node_end = json_skip_value(q, m.end);
            if (!node_end || *q != '{') return false;
            if (!first) out.push_back(',');
            first = false;
            if (!trim_ax_node(q, node_end, &out)) return false;
            kept++;
            q = node_end;
        }
        out += "]}";
        *json = std::move(out);
        return true;
    }
    return false;
}

// ---- DevTools: calls, events and the sessions of cross-site frames ----

std::string to_utf8(const wchar_t* s) {
    if (!s || !*s) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, &out[0], n, nullptr, nullptr);
    return out;
}

// The string value of "key" in a flat part of a JSON text, from a position; empty if absent.
std::wstring json_field(const std::wstring& j, const wchar_t* key, size_t from = 0) {
    std::wstring pat = std::wstring(L"\"") + key + L"\":\"";
    size_t at = j.find(pat, from);
    if (at == std::wstring::npos) return std::wstring();
    at += pat.size();
    std::wstring out;
    for (; at < j.size() && j[at] != L'"'; at++) {
        if (j[at] == L'\\' && at + 1 < j.size()) at++;
        out.push_back(j[at]);
    }
    return out;
}

std::string json_escape(const std::wstring& w) {
    std::string out = "\"";
    for (char c : to_utf8(w.c_str())) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char buf[8];
            snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

void dev_sessions_changed(wv_view* v) {
    std::string j = "[";
    for (size_t i = 0; i < v->dev_sessions.size(); i++) {
        auto& s = v->dev_sessions[i];
        if (i) j += ",";
        j += "{\"sessionId\":" + json_escape(s.id) + ",\"targetId\":" + json_escape(s.target) + ",\"type\":" + json_escape(s.type) +
             ",\"url\":" + json_escape(s.url) + ",\"parent\":" + json_escape(s.parent) + "}";
    }
    v->dev_sessions_json = j + "]";
    send_later(v, WV_EVENT_DEVTOOLS_SESSIONS, static_cast<int32_t>(v->dev_sessions.size()));
}

// A call whose answer nobody waits for.
void dev_fire(wv_view* v, const std::wstring& session, const wchar_t* method, const wchar_t* params) {
    auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });
    if (session.empty()) {
        v->web->CallDevToolsProtocolMethod(method, params, done.Get());
        return;
    }
    ComPtr<ICoreWebView2_11> web11;
    if (SUCCEEDED(v->web.As(&web11))) web11->CallDevToolsProtocolMethodForSession(session.c_str(), method, params, done.Get());
}

const wchar_t* const AUTO_ATTACH_ON = L"{\"autoAttach\":true,\"waitForDebuggerOnStart\":false,\"flatten\":true}";

HRESULT dev_subscribe(wv_view* v, std::map<std::wstring, DevSub>& into, const std::wstring& name,
                      std::function<void(const std::wstring& session, LPCWSTR json)> on_event) {
    if (into.count(name)) return S_OK;
    DevSub sub;
    HRESULT hr = v->web->GetDevToolsProtocolEventReceiver(name.c_str(), &sub.receiver);
    if (FAILED(hr)) return hr;
    hr = sub.receiver->add_DevToolsProtocolEventReceived(
        Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
            [on_event](ICoreWebView2*, ICoreWebView2DevToolsProtocolEventReceivedEventArgs* args) -> HRESULT {
                LPWSTR json = nullptr;
                std::wstring session;
                if (FAILED(args->get_ParameterObjectAsJson(&json)) || !json) return S_OK;
                ComPtr<ICoreWebView2DevToolsProtocolEventReceivedEventArgs2> args2;
                if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2)))) {
                    LPWSTR sid = nullptr;
                    if (SUCCEEDED(args2->get_SessionId(&sid)) && sid) session = sid;
                    CoTaskMemFree(sid);
                }
                on_event(session, json);
                CoTaskMemFree(json);
                return S_OK;
            }).Get(),
        &sub.token);
    if (FAILED(hr)) return hr;
    into[name] = sub;
    return S_OK;
}

void dev_unsubscribe_all(std::map<std::wstring, DevSub>& subs) {
    for (auto& s : subs) s.second.receiver->remove_DevToolsProtocolEventReceived(s.second.token);
    subs.clear();
}

// The first use of DevTools on a view: its frames' sessions are tracked from here.
void dev_enable(wv_view* v) {
    if (v->dev_on) return;
    v->dev_on = true;
    std::shared_ptr<bool> alive = v->alive;
    dev_subscribe(v, v->dev_internal, L"Target.attachedToTarget", [v, alive](const std::wstring& parent, LPCWSTR json) {
        if (!*alive || v->closing) return;
        std::wstring j = json;
        DevSession s;
        s.id = json_field(j, L"sessionId");
        size_t info = j.find(L"\"targetInfo\"");
        s.target = json_field(j, L"targetId", info == std::wstring::npos ? 0 : info);
        s.type = json_field(j, L"type", info == std::wstring::npos ? 0 : info);
        s.url = json_field(j, L"url", info == std::wstring::npos ? 0 : info);
        s.parent = parent;
        if (s.id.empty()) return;
        // The frames of that frame get sessions too.
        dev_fire(v, s.id, L"Target.setAutoAttach", AUTO_ATTACH_ON);
        v->dev_sessions.push_back(s);
        dev_sessions_changed(v);
    });
    dev_subscribe(v, v->dev_internal, L"Target.detachedFromTarget", [v, alive](const std::wstring&, LPCWSTR json) {
        if (!*alive || v->closing) return;
        std::wstring id = json_field(json, L"sessionId");
        for (size_t i = 0; i < v->dev_sessions.size(); i++) {
            if (v->dev_sessions[i].id == id) {
                v->dev_sessions.erase(v->dev_sessions.begin() + i);
                dev_sessions_changed(v);
                break;
            }
        }
    });
    dev_fire(v, std::wstring(), L"Target.setAutoAttach", AUTO_ATTACH_ON);
}

// goodnet's button on the Chrome Web Store (store_button.h).
const wchar_t STORE_ROOT[] = L"https://chromewebstore.google.com/";
const wchar_t STORE_WORLD[] = L"goodnet store";

bool store_address(const wchar_t* url) {
    return url && wcsncmp(url, STORE_ROOT, wcslen(STORE_ROOT)) == 0;
}

// A string as JSON.
std::wstring json_whole(const std::wstring& s) {
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') {
            out += L'\\';
            out += c;
        } else if (c < 0x20) {
            wchar_t buf[8];
            swprintf(buf, 8, L"\\u%04x", static_cast<unsigned>(c));
            out += buf;
        } else {
            out += c;
        }
    }
    return out + L"\"";
}

using DevAnswer = std::function<void(HRESULT, const std::wstring&)>;

// A DevTools call for the store's button, which is no use of DevTools by the host (dev_touch). The answer of a view that is
// gone is dropped.
void store_call(wv_view* v, const wchar_t* method, const std::wstring& params, DevAnswer then) {
    std::shared_ptr<bool> alive = v->alive;
    v->web->CallDevToolsProtocolMethod(method, params.c_str(),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([v, alive, then](HRESULT hr, LPCWSTR json) -> HRESULT {
            if (*alive && !v->closing && !v->dead) then(hr, json ? json : L"");
            return S_OK;
        }).Get());
}

// The next documents of the view get the store's script from their start.
void store_watch(wv_view* v) {
    if (v->store_on || !v->store_wanted) return;
    v->store_on = true;
    v->store_script_id.clear();
    dev_fire(v, std::wstring(), L"Page.enable", L"{}");
    std::wstring params = L"{\"source\":" + json_whole(STORE_SCRIPT) + L",\"worldName\":\"" + STORE_WORLD + L"\"}";
    store_call(v, L"Page.addScriptToEvaluateOnNewDocument", params, [v](HRESULT, const std::wstring& json) {
        if (v->store_on) v->store_script_id = json_field(json, L"identifier");
    });
}

// The view shows another site: its documents get no script of the store any more.
void store_leave(wv_view* v) {
    v->store_doc++;
    v->store_world.clear();
    if (!v->store_on) return;
    v->store_on = false;
    if (!v->store_script_id.empty()) {
        std::wstring params = L"{\"identifier\":" + json_whole(v->store_script_id) + L"}";
        dev_fire(v, std::wstring(), L"Page.removeScriptToEvaluateOnNewDocument", params.c_str());
    }
    if (!v->dev_on && !v->hide_on) dev_fire(v, std::wstring(), L"Page.disable", L"{}");
}

// What the script told: "found:<ID>", "missing:<ID>", "press:<ID>" or "unclear:<ID>". A press an agent sent is not the user's.
void store_told(wv_view* v, const std::wstring& what) {
    size_t at = what.find(L':');
    if (at == std::wstring::npos || what.size() != at + 33) return;
    std::wstring kind = what.substr(0, at), id = what.substr(at + 1);
    if (kind == L"press" || kind == L"unclear") {
        if (v->agent_pressed || (v->agent_presses > 0 && GetTickCount64() - v->agent_press_at < AGENT_PRESS_MS)) return;
        send_later_text(v, WV_EVENT_STORE_BUTTON, kind == L"press" ? WV_STORE_PRESSED : WV_STORE_UNCLEAR, id.c_str());
    } else if (kind == L"found") {
        send_later_text(v, WV_EVENT_STORE_BUTTON, WV_STORE_FOUND, id.c_str());
    } else if (kind == L"missing") {
        send_later_text(v, WV_EVENT_STORE_BUTTON, WV_STORE_MISSING, id.c_str());
    }
}

// Waits for what the script tells next: its promise is the answer.
void store_listen(wv_view* v) {
    int doc = v->store_doc;
    std::wstring params = L"{\"expression\":\"goodnetStore.next()\",\"awaitPromise\":true,\"returnByValue\":true,\"contextId\":" + v->store_world + L"}";
    store_call(v, L"Runtime.evaluate", params, [v, doc](HRESULT hr, const std::wstring& json) {
        if (doc != v->store_doc) return;
        if (FAILED(hr) || json.find(L"\"exceptionDetails\"") != std::wstring::npos) {
            v->store_world.clear();
            return;
        }
        store_told(v, json_field(json, L"value"));
        store_listen(v);
    });
}

void store_show(wv_view* v) {
    if (v->store_world.empty() || v->store_face.empty()) return;
    std::wstring params = L"{\"expression\":" + json_whole(L"goodnetStore.set(" + v->store_face + L")") + L",\"contextId\":" + v->store_world + L"}";
    dev_fire(v, std::wstring(), L"Runtime.evaluate", params.c_str());
}

// Finds the script's world in the document shown, and runs the script there if the document began without it.
void store_connect(wv_view* v) {
    int doc = ++v->store_doc;
    v->store_world.clear();
    store_call(v, L"Page.getFrameTree", L"{}", [v, doc](HRESULT hr, const std::wstring& tree) {
        size_t at = tree.find(L"\"frame\":{");
        std::wstring frame = FAILED(hr) || at == std::wstring::npos ? L"" : json_field(tree, L"id", at);
        if (doc != v->store_doc || frame.empty()) return;
        std::wstring world = L"{\"frameId\":" + json_whole(frame) + L",\"worldName\":\"" + STORE_WORLD + L"\"}";
        store_call(v, L"Page.createIsolatedWorld", world, [v, doc](HRESULT hr, const std::wstring& made) {
            const std::wstring key = L"\"executionContextId\":";
            size_t at = made.find(key);
            if (doc != v->store_doc || FAILED(hr) || at == std::wstring::npos) return;
            v->store_world = std::to_wstring(_wtoi(made.c_str() + at + key.size()));
            std::wstring run = L"{\"expression\":" + json_whole(STORE_SCRIPT) + L",\"contextId\":" + v->store_world + L"}";
            dev_fire(v, std::wstring(), L"Runtime.evaluate", run.c_str());
            store_show(v);
            store_listen(v);
        });
    });
}

// ---- The parts of pages the user has hidden (wv_hide_rules; the script: hide_script.h) ----

const wchar_t HIDE_WORLD[] = L"goodnet hide";
const wchar_t NEWS_WORLD[] = L"goodnet news";
std::map<int32_t, std::map<std::wstring, std::wstring>> hide_books;

// The site of an address as the host names it (hide_site in src/store/hidden_parts.iyi); "" for one that has none.
std::wstring hide_site(const std::wstring& url) {
    if (_wcsnicmp(url.c_str(), L"http://", 7) != 0 && _wcsnicmp(url.c_str(), L"https://", 8) != 0) return L"";
    size_t at = url.find(L"://") + 3;
    std::wstring host = url.substr(at, url.find_first_of(L"/?#", at) - at);
    size_t name = host.rfind(L'@');
    if (name != std::wstring::npos) host = host.substr(name + 1);
    if (host.empty()) return L"";
    bool number = host[0] == L'[';
    size_t end = host.find(number ? L']' : L':');
    if (end != std::wstring::npos) host = host.substr(0, number ? end + 1 : end);
    for (wchar_t& c : host) {
        if (c >= L'A' && c <= L'Z') c += 32;
    }
    return host.compare(0, 4, L"www.") == 0 && host.size() > 4 ? host.substr(4) : host;
}

// The rules for a page of the address, null for none.
const std::wstring* hide_rules(wv_view* v, const std::wstring& url) {
    auto book = hide_books.find(v->hide_book);
    if (!v->hide_book || book == hide_books.end()) return nullptr;
    auto site = book->second.find(hide_site(url));
    return site == book->second.end() ? nullptr : &site->second;
}

template <size_t N>
std::wstring joined(const wchar_t* const (&pieces)[N]) {
    std::wstring all;
    for (const wchar_t* piece : pieces) all += piece;
    return all;
}

std::wstring hide_source() {
    return joined(HIDE_SCRIPT);
}

std::wstring news_source() {
    return joined(NEWS_SCRIPT);
}

// What a script in a world of its own is: the name of the world, what its functions are called by, its text, and the events that
// what it tells and what it answers go to the host as.
struct WorldKind {
    const wchar_t* name;
    const wchar_t* global;
    std::wstring (*source)();
    int32_t told, said;
};
const WorldKind page_worlds[] = {
    {HIDE_WORLD, L"goodnetHide.", hide_source, WV_EVENT_HIDE_TOLD, WV_EVENT_HIDE_SAID},
    {NEWS_WORLD, L"goodnetNews.", news_source, WV_EVENT_NEWS_TOLD, WV_EVENT_NEWS_SAID},
};

// The text a Runtime.evaluate returned, with every escape in it read (json_field knows only quotes and backslashes); "" for none.
std::wstring world_said(const std::wstring& json) {
    const std::wstring key = L"\"value\":\"";
    size_t at = json.find(key);
    if (at == std::wstring::npos) return L"";
    std::wstring out;
    for (at += key.size(); at < json.size() && json[at] != L'"'; at++) {
        if (json[at] != L'\\' || at + 1 >= json.size()) {
            out += json[at];
            continue;
        }
        wchar_t c = json[++at];
        if (c == L'u' && at + 4 < json.size()) {
            out += static_cast<wchar_t>(wcstoul(json.substr(at + 1, 4).c_str(), nullptr, 16));
            at += 4;
        } else {
            out += c == L'n' ? L'\n' : c == L't' ? L'\t' : c == L'r' ? L'\r' : c;
        }
    }
    return out;
}

void hide_remove(wv_view* v, const std::wstring& id) {
    std::wstring params = L"{\"identifier\":" + json_whole(id) + L"}";
    dev_fire(v, std::wstring(), L"Page.removeScriptToEvaluateOnNewDocument", params.c_str());
}

// The longest a navigation waits for the engine to take that script: a page that hangs does not answer.
constexpr UINT HIDE_WAIT_MS = 400;
#ifdef WVSHIM_TEST
// Test hook: the engine gets the script this much later.
UINT test_hide_late = 0;
#endif

// Nothing waits any more: another navigation takes its place, or the user stops it.
void nav_drop(wv_view* v) {
    kill_timer(v->nav_wait_timer);
    v->nav_wait_timer = 0;
    v->nav_waits.clear();
}

void nav_go(wv_view* v) {
    std::wstring to = v->nav_waits;
    nav_drop(v);
    if (!to.empty()) v->web->Navigate(to.c_str());
}

// The next documents of the view are of this address: they get the script with the site's rules, or none. Told as a navigation
// starts, the engine mostly has it when the document begins; on a slow PC not always, so wv_view_navigate tells it before.
void hide_aim(wv_view* v, const std::wstring& url) {
    const std::wstring* rules = hide_rules(v, url);
    if (rules ? v->hide_on && v->hide_text == *rules : !v->hide_on) return;
    std::wstring old = v->hide_script_id;
    int turn = ++v->hide_turn;
    v->hide_script_id.clear();
    v->hide_on = rules != nullptr;
    v->hide_text = rules ? *rules : L"";
    if (rules) {
        dev_fire(v, std::wstring(), L"Page.enable", L"{}");
        std::wstring params = L"{\"source\":" + json_whole(hide_source() + L"\nglobalThis.goodnetHide?.rules(" + v->hide_text + L");") + L",\"worldName\":\"" + HIDE_WORLD + L"\"}";
        auto give = [v, turn, params] {
            store_call(v, L"Page.addScriptToEvaluateOnNewDocument", params, [v, turn](HRESULT, const std::wstring& json) {
                std::wstring id = json_field(json, L"identifier");
                // Another one is wanted by now.
                if (turn != v->hide_turn) {
                    if (!id.empty()) hide_remove(v, id);
                    return;
                }
                v->hide_script_id = id;
                nav_go(v);
            });
        };
#ifdef WVSHIM_TEST
        if (test_hide_late) {
            std::shared_ptr<bool> alive = v->alive;
            set_timer(test_hide_late, [v, alive, give] {
                if (*alive && !v->closing && !v->dead) give();
            });
        } else
#endif
            give();
    }
    if (!old.empty()) hide_remove(v, old);
    if (!rules && !v->dev_on && !v->store_on) dev_fire(v, std::wstring(), L"Page.disable", L"{}");
}

// Waits for what the script tells next: its promise is the answer.
void world_listen(wv_view* v, ScriptWorld* w) {
    const WorldKind& k = page_worlds[w->kind];
    int doc = v->world_doc, turn = w->turn;
    std::wstring params = L"{\"expression\":\"" + std::wstring(k.global) + L"next()\",\"awaitPromise\":true,\"returnByValue\":true,\"contextId\":" + w->id + L"}";
    store_call(v, L"Runtime.evaluate", params, [v, w, doc, turn, told = k.told](HRESULT hr, const std::wstring& json) {
        if (doc != v->world_doc || turn != w->turn) return;
        if (FAILED(hr) || json.find(L"\"exceptionDetails\"") != std::wstring::npos) {
            w->id.clear();
            return;
        }
        send_later_text(v, told, 0, world_said(json).c_str());
        world_listen(v, w);
    });
}

void world_run(wv_view* v, ScriptWorld* w, int32_t id, const std::wstring& call) {
    const WorldKind& k = page_worlds[w->kind];
    int doc = v->world_doc;
    std::wstring params = L"{\"expression\":" + json_whole(k.global + call) + L",\"returnByValue\":true,\"contextId\":" + w->id + L"}";
    store_call(v, L"Runtime.evaluate", params, [v, doc, id, said = k.said](HRESULT hr, const std::wstring& json) {
        if (id) send_later_text(v, said, id, FAILED(hr) || doc != v->world_doc ? L"" : world_said(json).c_str());
    });
}

// The calls that waited, once there is a world for them or there will be none.
void world_flush(wv_view* v, ScriptWorld* w) {
    w->joining = false;
    std::vector<std::pair<int32_t, std::wstring>> calls = std::move(w->calls);
    w->calls.clear();
    for (auto& c : calls) {
        if (!w->id.empty()) world_run(v, w, c.first, c.second);
        else if (c.first) send_later_text(v, page_worlds[w->kind].said, c.first, L"");
    }
}

// Finds the script's world in the document shown, and runs the script there when the document began without it.
void world_join(wv_view* v, ScriptWorld* w) {
    if (w->joining || !w->id.empty()) return;
    w->joining = true;
    int doc = v->world_doc, turn = w->turn;
    // Taken out on the way: another one is made if it was asked for again.
    auto late = [v, w, turn] {
        if (turn == w->turn) return false;
        w->joining = false;
        if (!w->calls.empty()) world_join(v, w);
        return true;
    };
    store_call(v, L"Page.getFrameTree", L"{}", [v, w, doc, late](HRESULT hr, const std::wstring& tree) {
        if (doc != v->world_doc || late()) return;
        const WorldKind& k = page_worlds[w->kind];
        size_t at = tree.find(L"\"frame\":{");
        std::wstring frame = FAILED(hr) || at == std::wstring::npos ? L"" : json_field(tree, L"id", at);
        if (frame.empty()) return world_flush(v, w);
        std::wstring world = L"{\"frameId\":" + json_whole(frame) + L",\"worldName\":\"" + k.name + L"\"}";
        store_call(v, L"Page.createIsolatedWorld", world, [v, w, doc, late, &k](HRESULT hr, const std::wstring& made) {
            if (doc != v->world_doc || late()) return;
            const std::wstring key = L"\"executionContextId\":";
            size_t at = made.find(key);
            if (FAILED(hr) || at == std::wstring::npos) return world_flush(v, w);
            w->id = std::to_wstring(_wtoi(made.c_str() + at + key.size()));
            std::wstring run = L"{\"expression\":" + json_whole(k.source()) + L",\"contextId\":" + w->id + L"}";
            dev_fire(v, std::wstring(), L"Runtime.evaluate", run.c_str());
            world_flush(v, w);
            world_listen(v, w);
        });
    });
}

void world_call(wv_view* v, ScriptWorld* w, int32_t id, const std::wstring& call) {
    if (!w->id.empty()) return world_run(v, w, id, call);
    w->calls.push_back({id, call});
    world_join(v, w);
}

// The document that had the worlds is gone.
void world_leave(wv_view* v) {
    v->world_doc++;
    for (ScriptWorld* w : {&v->hide, &v->news}) {
        w->id.clear();
        world_flush(v, w);
    }
}

void hide_call(wv_view* v, int32_t id, const std::wstring& call) {
    world_call(v, &v->hide, id, call);
}

// A document is there. One of a site with rules has the script already, or gets it now (a way to it that was not told before).
void hide_commit(wv_view* v, const std::wstring& url) {
    world_leave(v);
    hide_aim(v, url);
    if (const std::wstring* rules = hide_rules(v, url)) hide_call(v, 0, L"rules(" + *rules + L")");
}

// The address of the page shown.
std::wstring hide_here(wv_view* v) {
    LPWSTR s = nullptr;
    std::wstring here = SUCCEEDED(v->web->get_Source(&s)) && s ? s : L"";
    CoTaskMemFree(s);
    return here;
}

// Detaches from the frames and turns the domains the host used off.
void dev_disable(wv_view* v) {
    if (!v->dev_on) return;
    v->dev_on = false;
    bool hides = v->hide_on;
    // Page.disable does not take every script with it, and one that is given again would stand there twice.
    if (hides && !v->hide_script_id.empty()) hide_remove(v, v->hide_script_id);
    v->hide_script_id.clear();
    v->hide_on = false;
    for (auto& s : v->dev_sessions) {
        std::wstring p = L"{\"sessionId\":\"" + s.id + L"\"}";
        dev_fire(v, std::wstring(), L"Target.detachFromTarget", p.c_str());
    }
    bool had = !v->dev_sessions.empty();
    v->dev_sessions.clear();
    if (had) dev_sessions_changed(v);
    dev_fire(v, std::wstring(), L"Target.setAutoAttach", L"{\"autoAttach\":false,\"waitForDebuggerOnStart\":false,\"flatten\":true}");
    for (const wchar_t* m : {L"Page.disable", L"Runtime.disable", L"DOM.disable", L"Accessibility.disable"}) {
        dev_fire(v, std::wstring(), m, L"{}");
    }
    dev_unsubscribe_all(v->dev_internal);
    // The engine forgot the store's script with the rest.
    if (v->store_on) {
        v->store_on = false;
        store_watch(v);
    }
    if (hides) hide_aim(v, v->nav_url.empty() ? hide_here(v) : v->nav_url);
}

// A use of DevTools: it is on, and it is released after dev_idle_ms without another.
void dev_touch(wv_view* v) {
    dev_enable(v);
    kill_timer(v->dev_idle_timer);
    std::shared_ptr<bool> alive = v->alive;
    v->dev_idle_timer = set_timer(static_cast<UINT>(v->dev_idle_ms < 1 ? 1 : v->dev_idle_ms), [v, alive] {
        if (!*alive || v->closing) return;
        v->dev_idle_timer = 0;
        if (!v->dev_pending.empty()) {
            dev_touch(v);
            return;
        }
        dev_disable(v);
        send(v, WV_EVENT_DEVTOOLS_IDLE, 0, nullptr);
    });
}

// Everything DevTools holds goes with the view.
void dev_release(wv_view* v) {
    kill_timer(v->dev_idle_timer);
    v->dev_idle_timer = 0;
    for (auto& c : v->dev_pending) {
        kill_timer(c.second->timer);
        c.second->open = false;
    }
    v->dev_pending.clear();
    dev_unsubscribe_all(v->dev_subs);
    dev_unsubscribe_all(v->dev_internal);
    dev_unsubscribe_all(v->volume_subs);
    kill_timer(v->volume_timer);
    v->volume_timer = 0;
    v->dev_results.clear();
    v->dev_sessions.clear();
}

// ---- The volume of a page (wv_view_set_volume; the script and its answers: volume_script.h) ----

// The script knows the page's Web Audio graph. The other bits are WV_VOLUME_*.
const int32_t VOLUME_KNOWS = 64;

// Gives the next documents of the view the script of volume_next, or takes it from them.
void volume_sync(wv_view* v) {
    if (v->volume_adding || v->volume_script_for == v->volume_next) return;
    int want = v->volume_next;
    std::wstring old = v->volume_script_id;
    if (want == 100) {
        if (!old.empty()) v->web->RemoveScriptToExecuteOnDocumentCreated(old.c_str());
        v->volume_script_id.clear();
        v->volume_script_for = 100;
        v->volume_late = v->nav_open;
        return;
    }
    std::shared_ptr<bool> alive = v->alive;
    v->volume_adding = SUCCEEDED(v->web->AddScriptToExecuteOnDocumentCreated(
        volume_script(v->ear, want, true).c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [v, alive, old, want](HRESULT hr, LPCWSTR id) -> HRESULT {
                if (!*alive || v->closing || v->dead) return S_OK;
                v->volume_adding = false;
                if (FAILED(hr) || !id) return S_OK;
                // The new one is there first: no document gets none.
                if (!old.empty()) v->web->RemoveScriptToExecuteOnDocumentCreated(old.c_str());
                v->volume_script_id = id;
                v->volume_script_for = want;
                volume_sync(v);
                return S_OK;
            }).Get()));
}

using ScriptAnswer = std::function<void(const std::wstring& json)>;

// Runs a script in the page (no frame) or in a frame of it. The answer is "" when it could not run; it is dropped with the view.
void run_in(wv_view* v, const std::shared_ptr<FrameHook>& frame, const std::wstring& js, ScriptAnswer then) {
    std::shared_ptr<bool> alive = v->alive;
    auto done = Callback<ICoreWebView2ExecuteScriptCompletedHandler>([v, alive, then](HRESULT hr, LPCWSTR json) -> HRESULT {
        if (*alive && !v->closing && !v->dead) then(SUCCEEDED(hr) && json ? json : L"");
        return S_OK;
    });
    HRESULT hr;
    if (frame) {
        ComPtr<ICoreWebView2Frame2> frame2;
        hr = frame->frame.As(&frame2);
        if (SUCCEEDED(hr)) hr = frame2->ExecuteScript(js.c_str(), done.Get());
    } else {
        hr = v->web->ExecuteScript(js.c_str(), done.Get());
    }
    if (FAILED(hr)) then(L"");
}

bool volume_heard(wv_view* v) {
    if (v->volume_test_heard) return true;
    ComPtr<ICoreWebView2_8> web8;
    BOOL on = FALSE;
    return SUCCEEDED(v->web.As(&web8)) && SUCCEEDED(web8->get_IsDocumentPlayingAudio(&on)) && on;
}

// Whether the page is heard while nothing the script knows of is, for long enough: the engine goes on saying that a page is heard
// for some two seconds after its last sound.
const ULONGLONG VOLUME_STRANGE_MS = 2600;

bool volume_is_lost(wv_view* v, int32_t bits) {
    if (v->volume_lost || !v->volume_looked || v->volume_looking) return v->volume_lost;
    if ((bits & WV_VOLUME_PLAYS) || !(bits & WV_VOLUME_SCRIPT) || !volume_heard(v)) {
        v->volume_strange = 0;
        v->volume_stranger = 0;
        return false;
    }
    if (!v->volume_strange) v->volume_strange = GetTickCount64();
    v->volume_lost = ++v->volume_stranger >= 4 && GetTickCount64() - v->volume_strange >= VOLUME_STRANGE_MS;
    return v->volume_lost;
}

HRESULT put_muted(wv_view* v) {
    ComPtr<ICoreWebView2_8> web8;
    HRESULT hr = v->web.As(&web8);
    return FAILED(hr) ? hr : web8->put_IsMuted(v->muted || v->volume_muted ? TRUE : FALSE);
}

// At 0 % the engine mutes the page too, which holds for sound the script does not know of. It comes after the script has let the
// rest fade, and goes before that comes back.
void volume_mute(wv_view* v, bool on) {
    if (v->volume_muted == on) return;
    if (!on) {
        v->volume_muted = false;
        put_muted(v);
        return;
    }
    std::shared_ptr<bool> alive = v->alive;
    set_timer(120, [v, alive] {
        if (!*alive || v->closing || v->dead || v->volume != 0) return;
        v->volume_muted = true;
        put_muted(v);
    });
}

void volume_look(wv_view* v, bool unknown);

struct VolumeRound {
    int open = 1;
    int32_t bits = 0;
    bool late = false;
};

// Says something to the script in every document of the view (what: the members of the event's detail), gives those without one
// the script, and tells the host what they answered together. look: what the script does not know of is searched then, if need be.
void volume_ask(wv_view* v, const std::wstring& what, bool look) {
    int turn = ++v->volume_turn;
    auto round = std::make_shared<VolumeRound>();
    auto end = [v, round, turn, look] {
        if (--round->open > 0 || turn != v->volume_turn) return;
        // No document has the script after all: it is not spoken to again.
        if (!round->bits && v->volume == 100) v->volume_here = false;
        int32_t lost = v->volume != 100 && v->volume != 0 && volume_is_lost(v, round->bits) ? WV_VOLUME_RELOAD : 0;
        send_later(v, WV_EVENT_VOLUME, (round->bits & ~VOLUME_KNOWS) | lost);
        // Something is heard and nothing the script knows of plays: an element that is nowhere in the page.
        bool unknown = !(round->bits & WV_VOLUME_PLAYS) && volume_heard(v) && v->volume_looks < 3;
        if (look && round->bits && (round->late || unknown)) volume_look(v, unknown);
    };
    auto take = [round, end](const std::wstring& json) {
        int32_t bits = _wtoi(json.c_str());
        round->bits |= bits;
        if (bits && !(bits & VOLUME_KNOWS)) round->late = true;
        end();
    };
    std::vector<std::shared_ptr<FrameHook>> places = v->frames;
    places.insert(places.begin(), nullptr);
    round->open += static_cast<int>(places.size());
    std::wstring word = volume_word(v->ear, what);
    for (auto& place : places) {
        run_in(v, place, word, [v, place, turn, take](const std::wstring& json) {
            if (json != L"null" || v->volume == 100 || turn != v->volume_turn) return take(json);
            run_in(v, place, volume_script(v->ear, v->volume, false), take);
        });
    }
    end();
}

// A search for the media elements and the Web Audio graphs a page had before it got the script. DevTools names every element with
// a player, also one that is nowhere in the page, and says how many Web Audio contexts there are. Their nodes it does not name:
// the script goes through what the page can reach, in steps of some milliseconds (seek), and the engine's own search, which holds
// the page up for 13 ms for each MB of its heap, is only for a page so small that nobody notices.
// unknown: there is sound of which the script knows nothing.
struct VolumeLook {
    int doc = 0;
    bool unknown = false;
    // The second time through the frames, with the engine's search; when the steps have to end; and the page's own functions'
    // variables and bound things for the next step, as DevTools' arguments.
    bool whole = false;
    ULONGLONG until = 0;
    std::wstring anchor, ears;
    std::vector<std::wstring> scopes, things;
    int reading = 0;
    // The DevTools sessions to look through ("" is the page's own; the others are frames of other sites) and the frames of the
    // one at hand, with the contexts it told of and those found so far.
    std::vector<std::wstring> sessions, frames;
    size_t session = 0, frame = 0;
    int contexts = 0, held = 0;
};
using Look = std::shared_ptr<VolumeLook>;

void volume_call(wv_view* v, const Look& look, const wchar_t* method, const std::wstring& params, ScriptAnswer then) {
    std::shared_ptr<bool> alive = v->alive;
    auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([v, alive, look, then](HRESULT hr, LPCWSTR json) -> HRESULT {
        // Another document came: the look for the old one is over, and volume_looking belongs to the new one.
        if (*alive && !v->closing && !v->dead && look->doc == v->volume_doc) then(SUCCEEDED(hr) && json ? json : L"");
        return S_OK;
    });
    const std::wstring& session = look->sessions[look->session];
    ComPtr<ICoreWebView2_11> web11;
    HRESULT hr = session.empty() ? v->web->CallDevToolsProtocolMethod(method, params.c_str(), done.Get()) : v->web.As(&web11);
    if (web11) hr = web11->CallDevToolsProtocolMethodForSession(session.c_str(), method, params.c_str(), done.Get());
    if (FAILED(hr)) then(L"");
}

// The number that follows key in a DevTools answer; 0 without one.
int volume_number(const std::wstring& json, const std::wstring& key, size_t from = 0) {
    size_t at = json.find(key, from);
    return at == std::wstring::npos ? 0 : _wtoi(json.c_str() + at + key.size());
}

const wchar_t VOLUME_GROUP[] = L",\"objectGroup\":\"goodnet volume\"";

void volume_next_session(wv_view* v, const Look& look);
void volume_next_frame(wv_view* v, const Look& look);

// Walks through what a document holds, by the prototype all its elements and audio nodes have, and gives the script what it needs.
void volume_walk(wv_view* v, const Look& look, const std::wstring& proto) {
    auto next = [v, look](const std::wstring& json) {
        int said = volume_number(json, L"\"value\":");
        look->held += said / 1000;
        volume_call(v, look, L"Runtime.releaseObjectGroup", L"{\"objectGroup\":\"goodnet volume\"}", [v, look](const std::wstring&) {
            look->frame++;
            volume_next_frame(v, look);
        });
    };
    if (proto.empty()) return next(L"");
    volume_call(v, look, L"Runtime.queryObjects", L"{\"prototypeObjectId\":" + json_whole(proto) + VOLUME_GROUP + L"}", [v, look, next](const std::wstring& json) {
        std::wstring all = json_field(json, L"objectId");
        if (all.empty()) return next(L"");
        // The prototypes are among them, and throw when they are asked for anything.
        std::wstring js = L"function () { const found = [], live = new Set(); for (const x of this) try {"
                          L" if (x instanceof HTMLMediaElement) { x.paused; found.push(x); }"
                          L" else if (x instanceof AudioNode) { const c = x.context; found.push(x); if (c instanceof AudioContext) live.add(c); } } catch (e) {}"
                          L" const v = " + volume_of(v->ear) + L"; return live.size * 1000 + (v ? v({ __proto__: null, found }) : 0); }";
        volume_call(v, look, L"Runtime.callFunctionOn", L"{\"objectId\":" + json_whole(all) + L",\"returnByValue\":true,\"functionDeclaration\":" + json_whole(js) + L"}", next);
    });
}

// The most memory a page's own objects may take for the engine's search: some 45 ms. With no more than the second there may be
// garbage in it, which is taken out first: 0.4 ms for each MB.
const int VOLUME_SMALL = 3500000, VOLUME_SWEPT = 60000000;
// How long the search in steps may go on, all steps and frames together.
const ULONGLONG VOLUME_SEEK_MS = 6000;

void volume_step(wv_view* v, const Look& look);

// A list of an answer of Runtime.getProperties, by its key: "" without one. The order of the lists is not fixed.
std::wstring volume_part(const std::wstring& json, const wchar_t* key) {
    std::wstring pat = std::wstring(L"\"") + key + L"\":[";
    size_t from = json.find(pat);
    if (from == std::wstring::npos) return std::wstring();
    from += pat.size() - 1;
    int depth = 0;
    bool text = false;
    for (size_t at = from; at < json.size(); at++) {
        wchar_t c = json[at];
        if (text) {
            if (c == L'\\') at++;
            else if (c == L'"') text = false;
        } else if (c == L'"') {
            text = true;
        } else if (c == L'[' || c == L'{') {
            depth++;
        } else if ((c == L']' || c == L'}') && --depth == 0) {
            return json.substr(from, at + 1 - from);
        }
    }
    return std::wstring();
}

// The ids of the objects in such a list. A quote within a text has a backslash before it, so no text of the page looks like one.
std::vector<std::wstring> volume_ids(const std::wstring& part) {
    std::vector<std::wstring> ids;
    const std::wstring key = L"\"objectId\":\"";
    for (size_t at = part.find(key); at != std::wstring::npos; at = part.find(key, at + 1)) ids.push_back(json_field(part, L"objectId", at));
    return ids;
}

// One function (or an object with private members) was read: its variables, what it is bound to, and those members.
void volume_read(const Look& look, const std::wstring& json) {
    std::wstring own = volume_part(json, L"internalProperties");
    for (const wchar_t* k : {L"[[Scopes]]", L"[[TargetFunction]]", L"[[BoundThis]]", L"[[BoundArgs]]"}) {
        size_t at = own.find(std::wstring(L"\"name\":\"") + k + L"\"");
        if (at == std::wstring::npos) continue;
        size_t id = own.find(L"\"objectId\":\"", at), next = own.find(L"\"name\":\"", at + 1);
        if (id < next) (k[2] == L'S' ? look->scopes : look->things).push_back(json_field(own, L"objectId", id));
    }
    for (auto& id : volume_ids(volume_part(json, L"privateProperties"))) look->things.push_back(id);
}

// A step of the search in a frame gave functions to read: all at once, then the next step.
void volume_open(wv_view* v, const Look& look, const std::wstring& list) {
    std::vector<std::wstring> ids = volume_ids(volume_part(list, L"result"));
    look->reading = static_cast<int>(ids.size());
    if (!look->reading) return volume_step(v, look);
    for (auto& id : ids) {
        volume_call(v, look, L"Runtime.getProperties", L"{\"ownProperties\":true,\"objectId\":" + json_whole(id) + L"}", [v, look](const std::wstring& json) {
            volume_read(look, json);
            if (--look->reading == 0) volume_step(v, look);
        });
    }
}

// The next step of the search in steps (volume_script.h, seek).
void volume_step(wv_view* v, const Look& look) {
    std::wstring args = look->ears.empty() ? L"{\"value\":null}" : L"{\"objectId\":" + json_whole(look->ears) + L"}";
    bool over = GetTickCount64() > look->until;
    args += L",{\"value\":" + std::to_wstring(over ? -1 : static_cast<int>(look->scopes.size())) + L"}";
    for (auto* ids : {&look->scopes, &look->things}) {
        for (auto& id : *ids) args += L",{\"objectId\":" + json_whole(id) + L"}";
        ids->clear();
    }
    std::wstring js = L"function (listeners, n, ...more) { const v = " + volume_of(v->ear) + L"; return v ? v({ __proto__: null, seek: n < 0 ? 'end' : 'on', listeners, n, more }) : 0; }";
    volume_call(v, look, L"Runtime.callFunctionOn", L"{\"objectId\":" + json_whole(look->anchor) + L",\"arguments\":[" + args + L"],\"functionDeclaration\":" + json_whole(js) + VOLUME_GROUP + L"}", [v, look](const std::wstring& json) {
        std::wstring fns = json_field(json, L"objectId");
        if (!fns.empty() && json.find(L"\"exceptionDetails\"") == std::wstring::npos) {
            if (json.find(L"\"description\":\"Array(0)\"") != std::wstring::npos) return volume_step(v, look);
            return volume_call(v, look, L"Runtime.getProperties", L"{\"ownProperties\":true,\"objectId\":" + json_whole(fns) + L"}", [v, look](const std::wstring& list) { volume_open(v, look, list); });
        }
        look->held += volume_number(json, L"\"value\":");
        volume_call(v, look, L"Runtime.releaseObjectGroup", L"{\"objectGroup\":\"goodnet volume\"}", [v, look](const std::wstring&) {
            look->frame++;
            volume_next_frame(v, look);
        });
    });
}

// Begins the search in steps in the frame whose object this is. DevTools has a function that tells the listeners of something.
void volume_seek(wv_view* v, const Look& look, const std::wstring& anchor) {
    look->anchor = anchor;
    look->scopes.clear();
    look->things.clear();
    if (anchor.empty()) {
        look->frame++;
        return volume_next_frame(v, look);
    }
    // An object's id is <engine>.<its frame's world>.<number>.
    size_t dot = anchor.find(L'.');
    std::wstring world = dot == std::wstring::npos ? L"" : L",\"contextId\":" + std::to_wstring(_wtoi(anchor.c_str() + dot + 1));
    volume_call(v, look, L"Runtime.evaluate", L"{\"expression\":\"getEventListeners\",\"includeCommandLineAPI\":true" + world + VOLUME_GROUP + L"}", [v, look](const std::wstring& json) {
        look->ears = json.find(L"\"exceptionDetails\"") == std::wstring::npos ? json_field(json, L"objectId") : std::wstring();
        volume_step(v, look);
    });
}

void volume_next_frame(wv_view* v, const Look& look) {
    if (look->frame >= look->frames.size() || (look->whole && look->held >= look->contexts)) {
        if (!look->whole && look->held < look->contexts) {
            // Not all contexts were found by what the page can reach.
            auto size = [](const std::wstring& json) { return json.empty() ? INT_MAX : volume_number(json, L"\"usedSize\":"); };
            auto go = [v, look](bool little) {
                look->frame = little ? 0 : look->frames.size();
                look->whole = true;
                look->held = 0;
                volume_next_frame(v, look);
            };
            return volume_call(v, look, L"Runtime.getHeapUsage", L"{}", [v, look, size, go](const std::wstring& json) {
                if (size(json) <= VOLUME_SMALL || size(json) > VOLUME_SWEPT) return go(size(json) <= VOLUME_SMALL);
                volume_call(v, look, L"HeapProfiler.collectGarbage", L"{}", [v, look, size, go](const std::wstring&) {
                    volume_call(v, look, L"Runtime.getHeapUsage", L"{}", [size, go](const std::wstring& json) { go(size(json) <= VOLUME_SMALL); });
                });
            });
        }
        look->session++;
        return volume_next_session(v, look);
    }
    auto walk = [v, look](const std::wstring& json) {
        std::wstring anchor = json_field(json, L"objectId");
        look->whole ? volume_walk(v, look, anchor) : volume_seek(v, look, anchor);
    };
    if (look->frame == 0) return volume_call(v, look, L"Runtime.evaluate", std::wstring(L"{\"expression\":\"EventTarget.prototype\"") + VOLUME_GROUP + L"}", walk);
    // The main world of a frame in the same process is reached through its document.
    volume_call(v, look, L"DOM.getFrameOwner", L"{\"frameId\":" + json_whole(look->frames[look->frame]) + L"}", [v, look, walk](const std::wstring& json) {
        int owner = volume_number(json, L"\"backendNodeId\":");
        volume_call(v, look, L"DOM.describeNode", L"{\"depth\":0,\"pierce\":true,\"backendNodeId\":" + std::to_wstring(owner) + L"}", [v, look, walk](const std::wstring& json) {
            size_t at = json.find(L"\"contentDocument\"");
            int doc = at == std::wstring::npos ? 0 : volume_number(json, L"\"backendNodeId\":", at);
            volume_call(v, look, L"DOM.resolveNode", L"{\"backendNodeId\":" + std::to_wstring(doc) + VOLUME_GROUP + L"}", [v, look, walk](const std::wstring& json) {
                std::wstring id = json_field(json, L"objectId");
                if (id.empty()) return walk(L"");
                volume_call(v, look, L"Runtime.callFunctionOn", L"{\"objectId\":" + json_whole(id) + L",\"functionDeclaration\":\"function () { return this.defaultView.EventTarget.prototype; }\"" + VOLUME_GROUP + L"}", walk);
            });
        });
    });
}

// Asks the page again some times after a search: only that shows whether something is heard that was not found.
void volume_listen(wv_view* v, int times) {
    kill_timer(v->volume_timer);
    v->volume_timer = 0;
    if (times <= 0 || v->volume_lost) return;
    std::shared_ptr<bool> alive = v->alive;
    v->volume_timer = set_timer(700, [v, alive, times] {
        if (!*alive || v->closing || v->dead) return;
        v->volume_timer = 0;
        if (v->volume == 100 || v->volume == 0 || !v->volume_here) return;
        volume_ask(v, L"", false);
        volume_listen(v, times - 1);
    });
}

// Gives the script the elements DevTools named.
void volume_elements(wv_view* v, const Look& look, std::vector<int> nodes, ScriptAnswer then) {
    if (nodes.empty()) return then(L"");
    int node = nodes.back();
    nodes.pop_back();
    volume_call(v, look, L"DOM.resolveNode", L"{\"backendNodeId\":" + std::to_wstring(node) + VOLUME_GROUP + L"}", [v, look, nodes, then](const std::wstring& json) {
        std::wstring id = json_field(json, L"objectId");
        if (id.empty()) return volume_elements(v, look, nodes, then);
        std::wstring js = L"function () { const v = " + volume_of(v->ear) + L"; if (v) v({ __proto__: null, found: [this] }); }";
        volume_call(v, look, L"Runtime.callFunctionOn", L"{\"objectId\":" + json_whole(id) + L",\"functionDeclaration\":" + json_whole(js) + L"}", [v, look, nodes, then](const std::wstring&) { volume_elements(v, look, nodes, then); });
    });
}

void volume_next_session(wv_view* v, const Look& look) {
    if (look->session >= look->sessions.size()) {
        v->volume_looking = false;
        v->volume_looked = true;
        volume_ask(v, L"found: []", false);
        return volume_listen(v, 8);
    }
    look->frame = 0;
    look->held = 0;
    look->whole = false;
    look->frames.clear();
    v->volume_contexts = 0;
    v->volume_media.clear();
    // Turned on, they tell of every player and every context there is.
    volume_call(v, look, L"Media.enable", L"{}", [](const std::wstring&) {});
    volume_call(v, look, L"Media.disable", L"{}", [](const std::wstring&) {});
    volume_call(v, look, L"WebAudio.enable", L"{}", [v, look](const std::wstring&) {
        volume_call(v, look, L"WebAudio.disable", L"{}", [v, look](const std::wstring&) {
        look->contexts = v->volume_contexts;
        volume_elements(v, look, v->volume_media, [v, look](const std::wstring&) {
            if (look->contexts == 0) {
                look->session++;
                return volume_next_session(v, look);
            }
            volume_call(v, look, L"Page.getFrameTree", L"{}", [v, look](const std::wstring& tree) {
                const std::wstring key = L"\"frame\":{";
                for (size_t at = tree.find(key); at != std::wstring::npos; at = tree.find(key, at + 1)) look->frames.push_back(json_field(tree, L"id", at));
                volume_next_frame(v, look);
            });
        });
        });
    });
}

void volume_look(wv_view* v, bool unknown) {
    if (v->volume_looking) return;
    v->volume_looking = true;
    if (unknown) v->volume_looks++;
    dev_subscribe(v, v->volume_subs, L"WebAudio.contextCreated", [v](const std::wstring&, LPCWSTR json) {
        if (wcsstr(json, L"\"contextType\":\"realtime\"") && !wcsstr(json, L"\"contextState\":\"closed\"")) v->volume_contexts++;
    });
    dev_subscribe(v, v->volume_subs, L"Media.playerCreated", [v](const std::wstring&, LPCWSTR json) {
        if (int node = volume_number(json, L"\"domNodeId\":")) v->volume_media.push_back(node);
    });
    auto look = std::make_shared<VolumeLook>();
    look->doc = v->volume_doc;
    look->unknown = unknown;
    look->until = GetTickCount64() + VOLUME_SEEK_MS;
    look->sessions.push_back(L"");
    if (v->frames.empty()) return volume_next_session(v, look);
    // Frames of other sites have sessions of their own, told of a moment after DevTools is on.
    dev_touch(v);
    std::shared_ptr<bool> alive = v->alive;
    set_timer(150, [v, alive, look] {
        if (!*alive || v->closing || v->dead || look->doc != v->volume_doc) return;
        for (auto& s : v->dev_sessions) if (s.type == L"iframe") look->sessions.push_back(s.id);
        volume_next_session(v, look);
    });
}

// A dialog's message is cut here, in UTF-16 units; the host cuts it further to what it shows.
const size_t DIALOG_TEXT_MAX = 2000;

std::wstring cut_text(const wchar_t* s) {
    std::wstring t = s ? s : L"";
    if (t.size() > DIALOG_TEXT_MAX) {
        size_t n = DIALOG_TEXT_MAX;
        if (t[n - 1] >= 0xD800 && t[n - 1] <= 0xDBFF) n--;
        t.resize(n);
    }
    return t;
}

// Holds the dialog by its deferral and posts it; the host answers from the message loop.
// A dialog raised while a navigation is starting is cancelled here, never held: the
// document it belongs to is on its way out, and answering it after the new one commits
// would end the browser process.
void dialog_opening(wv_view* v, ICoreWebView2ScriptDialogOpeningEventArgs* args) {
    if (v->closing || v->nav_open) return;
    HeldDialog d;
    d.args = args;
    COREWEBVIEW2_SCRIPT_DIALOG_KIND kind;
    LPWSTR uri = nullptr, message = nullptr, text = nullptr;
    bool ok = SUCCEEDED(args->get_Kind(&kind)) && SUCCEEDED(args->get_Uri(&uri)) &&
              SUCCEEDED(args->get_Message(&message)) && SUCCEEDED(args->get_DefaultText(&text));
    // The user kept the page and did nothing since: not accepted, so it stays, and nobody is asked again.
    bool nagging = ok && kind == COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD && v->kept && !v->probing;
    ok = ok && !nagging && SUCCEEDED(args->GetDeferral(&d.deferral));
    if (ok) {
        d.kind = static_cast<int32_t>(kind);
        d.uri = uri ? uri : L"";
        d.default_text = cut_text(text);
        int32_t id = ++v->last_dialog;
        v->dialogs.emplace(id, d);
        // Not posted, the host would never answer it and the page would wait for good.
        if (!send_later_text(v, WV_EVENT_DIALOG, id, cut_text(message).c_str())) {
            v->dialogs.erase(id);
            d.deferral->Complete();
        }
    } else if (d.deferral) {
        d.deferral->Complete();
    }
    CoTaskMemFree(uri);
    CoTaskMemFree(message);
    CoTaskMemFree(text);
}

// Posts every trusted click and auxclick of the top document, with its button and
// modifiers, before the page's own listeners run. The nonce stays in the closure, which
// is strict, so no function.caller reaches it. The getters and the instanceof check are
// taken from the engine before any script of the page runs: a page that redefines
// MouseEvent.prototype.button, a getter or Symbol.hasInstance later changes nothing.
std::wstring click_script(const std::wstring& nonce) {
    return L"(() => {"
           L" 'use strict';"
           L" const w = window.chrome && window.chrome.webview;"
           L" if (!w || window !== window.top) return;"
           L" const post = w.postMessage.bind(w);"
           L" const apply = Reflect.apply;"
           L" const has = Function.prototype[Symbol.hasInstance];"
           L" const Mouse = MouseEvent;"
           L" const get = k => Object.getOwnPropertyDescriptor(Mouse.prototype, k).get;"
           L" const button = get('button'), ctrl = get('ctrlKey'), meta = get('metaKey'), shift = get('shiftKey');"
           L" const tag = 'goodnet-click:" + nonce + L":';"
           L" const report = e => {"
           L"  if (!apply(has, Mouse, [e]) || !e.isTrusted) return;"
           L"  post(tag + apply(button, e, []) + ':' + (apply(ctrl, e, []) || apply(meta, e, []) ? 1 : 0) + (apply(shift, e, []) ? 1 : 0));"
           L" };"
           L" addEventListener('click', report, true);"
           L" addEventListener('auxclick', report, true);"
           L"})();";
}

// Posts which devices and connections the page uses, as the page's own calls show them:
// the engine does not say. A letter is posted the first time its kind is seen. The
// functions, the nonce and the sent letters stay in the closure, which is strict; every
// method keeps its result, error and `this`, since the wrapper only notes the call and
// then runs the original. The requests for a device or port are noted when called (a
// chooser may be open); the lists of devices already allowed, when they are not empty.
// Every lookup is guarded: an API may not exist. What stands in for a method is a Proxy of it, so the page never sees a
// text of goodnet's; its traps have no prototype, where a page could put one of its own.
// A camera, a microphone, a shared screen and a connection end: 'm' and 'r' while one is in use, 'M' and 'R' after it, looked at every 2 s while there is one. 'f' for each
// file the user chooses, drops or pastes there (its input may be outside the document, where only its own listener
// hears of it): whether the page still uploads it, nobody tells. 'c' and 'a' while a track of the camera or of the
// microphone that getUserMedia gave, or a clone of one, is live, 'C' and 'A' once none is: when the page stops the last
// one or the engine ends it, at once. Asking for one is no use of it yet. The host's word (ear) STOP_CAMERA or
// STOP_MICROPHONE stops them, and the page is told by the event it gets when a device goes. 'g' for each press of the user
// that gives the page an activation of its own (the mouse, a touch, a key but Escape), as it goes
// down: a page may act on the press, before there is a click. A script cannot make these trusted.
// names: with the part that knows the fields for a name (names_script.h).
#ifdef WVSHIM_TEST
bool made_up_screen = false;
const wchar_t MADE_UP_SCREEN[] = L"if (globalThis.MediaDevices) { window.madeUp = 1; MediaDevices.prototype.getDisplayMedia = function (o) {"
                                 L" return o && o.no ? Promise.reject(new DOMException('no', 'NotAllowedError')) : Promise.resolve(document.createElement('canvas').captureStream()); }; }";
#endif

std::wstring busy_script(const std::wstring& nonce, const std::wstring& ear, bool names) {
    std::wstring first;
#ifdef WVSHIM_TEST
    if (made_up_screen) first = MADE_UP_SCREEN;
#endif
    return first + L"const " + ear + L" = (() => {"
           L" 'use strict';"
           L" const w = window.chrome && window.chrome.webview;"
           L" if (!w) return;"
           L" const post = w.postMessage.bind(w);"
           L" const apply = Reflect.apply, construct = Reflect.construct, define = Object.defineProperty;"
           L" const describe = Object.getOwnPropertyDescriptor, then = Promise.prototype.then, isArray = Array.isArray;"
           L" const Px = Proxy, stand = (orig, run) => new Px(orig, { __proto__: null, apply(o, self, args) { return run(self, args); } });"
           L" const tag = 'goodnet-busy:" + nonce + L":';"
           L" const bits = { h: 1, u: 2, s: 4, b: 8, e: 64 };"
           L" let seen = 0, names = null, told = null, taken = null;"
           // Puts one at the end of a list. By its index the page would get it, when its lists have a setter of the page's for that.
           L" const add = (l, x) => { define(l, l.length, { __proto__: null, value: x, writable: true, enumerable: true, configurable: true }); };"
           L" const flag = k => {"
           L"  try { const b = bits[k]; if (seen & b) return; seen |= b; post(tag + k); } catch (e) {}"
           L" };"
           L" const used = (r, k) => {"
           L"  try { apply(then, r, [v => { if (isArray(v) ? v.length > 0 : !!v) flag(k); }, () => {}]); } catch (e) {}"
           L" };"
           L" const wrap = (cls, name, k, listing) => {"
           L"  try {"
           L"   const C = globalThis[cls];"
           L"   const proto = C && C.prototype;"
           L"   const d = proto && describe(proto, name);"
           L"   const orig = d && d.value;"
           L"   if (typeof orig !== 'function') return;"
           L"   const f = stand(orig, (self, args) => {"
           L"    if (!listing) flag(k);"
           L"    const r = apply(orig, self, args);"
           L"    if (listing) used(r, k);"
           L"    return r;"
           L"   });"
           L"   define(proto, name, { value: f, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  } catch (e) {}"
           L" };"
           L" const calls = ["
           L"  ['HID', 'requestDevice', 'h', 0], ['HID', 'getDevices', 'h', 1],"
           L"  ['HIDDevice', 'open', 'h', 0], ['HIDDevice', 'sendReport', 'h', 0],"
           L"  ['HIDDevice', 'sendFeatureReport', 'h', 0], ['HIDDevice', 'receiveFeatureReport', 'h', 0],"
           L"  ['USB', 'requestDevice', 'u', 0], ['USB', 'getDevices', 'u', 1], ['USBDevice', 'open', 'u', 0],"
           L"  ['Serial', 'requestPort', 's', 0], ['Serial', 'getPorts', 's', 1], ['SerialPort', 'open', 's', 0],"
           L"  ['Bluetooth', 'requestDevice', 'b', 0], ['BluetoothRemoteGATTServer', 'connect', 'b', 0]"
           L" ];"
           L" for (let i = 0; i < calls.length; i++) wrap(calls[i][0], calls[i][1], calls[i][2], calls[i][3]);"
           L" const getter = (name, k) => { const C = globalThis[name]; return (C && describe(C.prototype, k) || {}).get; };"
           L" const listen = EventTarget.prototype.addEventListener, later = setTimeout;"
           L" const trackOf = globalThis.MediaStream && MediaStream.prototype.getTracks, trackState = getter('MediaStreamTrack', 'readyState');"
           L" const peerState = getter('RTCPeerConnection', 'connectionState');"
           L" const trackKind = getter('MediaStreamTrack', 'kind'), trackProto = globalThis.MediaStreamTrack && MediaStreamTrack.prototype, stopOne = trackProto && trackProto.stop, send = EventTarget.prototype.dispatchEvent, Ev = Event;"
           L" let streams = [], links = [], mine = [], asking = 0, waits = false, media = false, call = false, cam = false, mic = false;"
           L" const lives = t => { try { return apply(trackState, t, []) === 'live'; } catch (e) { return false; } };"
           L" const kind = t => apply(trackKind, t, []);"
           L" const holds = t => { for (let i = 0; i < mine.length; i++) if (mine[i] === t) return true; return false; };"
           L" const tellLive = () => {"
           L"  let c = false, a = false;"
           L"  for (let i = 0; i < mine.length; i++) if (lives(mine[i])) { if (kind(mine[i]) === 'video') c = true; else a = true; }"
           L"  const m = asking > 0 || streams.length > 0 || c || a, r = links.length > 0;"
           L"  try { if (m !== media) { media = m; post(tag + (m ? 'm' : 'M')); } if (r !== call) { call = r; post(tag + (r ? 'r' : 'R')); } } catch (e) {}"
           L"  try { if (c !== cam) { cam = c; post(tag + (c ? 'c' : 'C')); } if (a !== mic) { mic = a; post(tag + (a ? 'a' : 'A')); } } catch (e) {}"
           L" };"
           L" const talks = pc => { const s = apply(peerState, pc, []); return s === 'connecting' || s === 'connected' || s === 'disconnected'; };"
           L" const sift = () => {"
           L"  const s = [], p = [], k = [];"
           L"  for (let i = 0; i < mine.length; i++) if (lives(mine[i])) add(k, mine[i]);"
           L"  mine = k;"
           L"  for (let i = 0; i < streams.length; i++) {"
           L"   try { const t = apply(trackOf, streams[i], []); for (let j = 0; j < t.length; j++) if (apply(trackState, t[j], []) === 'live') { add(s, streams[i]); break; } } catch (e) {}"
           L"  }"
           L"  for (let i = 0; i < links.length; i++) { try { if (talks(links[i])) add(p, links[i]); } catch (e) {} }"
           L"  streams = s; links = p;"
           L"  tellLive();"
           L" };"
           L" const look = () => { waits = false; sift(); again(); };"
           L" const again = () => { if (!waits && streams.length + links.length + mine.length > 0) { waits = true; later(look, 2000); } };"
           L" const keep = t => { if (holds(t) || !lives(t)) return; add(mine, t); try { apply(listen, t, ['ended', sift]); } catch (e) {} };"
           L" const keepAll = (s, want) => { try { const t = apply(trackOf, s, []); for (let i = 0; i < t.length; i++) if (want(t[i])) keep(t[i]); } catch (e) {} };"
           L" const after = (proto, name, then) => {"
           L"  try {"
           L"   const d = proto && describe(proto, name), orig = d && d.value;"
           L"   if (typeof orig !== 'function') return;"
           L"   const f = stand(orig, (self, args) => { const r = apply(orig, self, args); try { then(self, r); } catch (e) {} return r; });"
           L"   define(proto, name, { value: f, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  } catch (e) {}"
           L" };"
           L" after(trackProto, 'stop', t => { if (holds(t)) sift(); });"
           L" after(trackProto, 'clone', (t, r) => { if (holds(t)) { keep(r); tellLive(); } });"
           L" after(globalThis.MediaStream && MediaStream.prototype, 'clone', (s, r) => {"
           L"  const kinds = { __proto__: null }, t = apply(trackOf, s, []);"
           L"  for (let i = 0; i < t.length; i++) if (holds(t[i])) kinds[kind(t[i])] = true;"
           L"  keepAll(r, x => kinds[kind(x)] === true); tellLive();"
           L" });"
           L" const quit = k => {"
           L"  const t = mine;"
           L"  for (let i = 0; i < t.length; i++) { try { if (lives(t[i]) && kind(t[i]) === k) { apply(stopOne, t[i], []); apply(send, t[i], [new Ev('ended')]); } } catch (e) {} }"
           L"  sift();"
           L" };"
           L" const media1 = (cls, name) => {"
           L"  try {"
           L"   const proto = globalThis[cls] && globalThis[cls].prototype, d = proto && describe(proto, name), orig = d && d.value;"
           L"   if (typeof orig !== 'function') return;"
           L"   const f = stand(orig, (self, args) => {"
           L"    asking++; tellLive();"
           L"    let over = false;"
           L"    const done = v => { if (over) return; over = true; asking--; if (v) { add(streams, v); if (name !== 'getDisplayMedia') keepAll(v, () => true); else { try { post(tag + 'z'); } catch (e) {} } } tellLive(); again(); };"
           L"    try {"
           L"     if (cls === 'Navigator') { const ok = args[1], no = args[2]; if (typeof ok === 'function') args[1] = function (v) { done(v); return apply(ok, this, [v]); }; if (typeof no === 'function') args[2] = function (e) { done(); return apply(no, this, [e]); }; return apply(orig, self, args); }"
           L"     const r = apply(orig, self, args);"
           L"     apply(then, r, [done, () => done()]);"
           L"     return r;"
           L"    } catch (e) { done(); throw e; }"
           L"   });"
           L"   define(proto, name, { value: f, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  } catch (e) {}"
           L" };"
           L" media1('MediaDevices', 'getUserMedia'); media1('MediaDevices', 'getDisplayMedia');"
           L" media1('Navigator', 'getUserMedia'); media1('Navigator', 'webkitGetUserMedia');"
           L" const at = getter('Event', 'currentTarget');"
           L" const linked = e => { try { const pc = apply(at, e, []); if (talks(pc)) { for (let i = 0; i < links.length; i++) if (links[i] === pc) return; add(links, pc); tellLive(); again(); } } catch (x) {} };"
           L" const peers = ['RTCPeerConnection', 'webkitRTCPeerConnection'];"
           L" for (let i = 0; i < peers.length; i++) {"
           L"  try {"
           L"   const d = describe(window, peers[i]);"
           L"   const orig = d && d.value;"
           L"   if (typeof orig !== 'function') continue;"
           L"   const proxy = new Px(orig, { __proto__: null, construct(target, args, newTarget) { const pc = construct(target, args, newTarget); try { apply(listen, pc, ['connectionstatechange', linked]); } catch (e) {} return pc; } });"
           L"   define(window, peers[i], { value: proxy, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  } catch (e) {}"
           L" }"
           L" const filesOf = getter('HTMLInputElement', 'files'), kindOf = getter('HTMLInputElement', 'type'), within = getter('Node', 'isConnected');"
           L" const pathOf = Event.prototype.composedPath, dragged = getter('DragEvent', 'dataTransfer'), pasted = getter('ClipboardEvent', 'clipboardData'), carried = getter('DataTransfer', 'files');"
           L" const given = files => e => { try { if (!e.isTrusted) return; const f = files(e); if (f && f.length > 0) post(tag + 'f'); } catch (x) {} };"
           L" const chosen = given(e => apply(filesOf, apply(pathOf, e, [])[0], []));"
           L" try {"
           L"  addEventListener('input', chosen, true);"
           L"  addEventListener('drop', given(e => apply(carried, apply(dragged, e, []), [])), true);"
           L"  addEventListener('paste', given(e => apply(carried, apply(pasted, e, []), [])), true);"
           L" } catch (e) {}"
           L" const opens = [['HTMLElement', 'click'], ['HTMLInputElement', 'showPicker']];"
           L" for (let i = 0; i < opens.length; i++) {"
           L"  try {"
           L"   const proto = globalThis[opens[i][0]].prototype, name = opens[i][1], d = describe(proto, name), orig = d.value;"
           L"   const f = stand(orig, (self, args) => { try { if (apply(kindOf, self, []) === 'file' && !apply(within, self, [])) apply(listen, self, ['input', chosen]); } catch (e) {} return apply(orig, self, args); });"
           L"   define(proto, name, { value: f, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  } catch (e) {}"
           L" }"
           L" let video = false, doc = false, shown = false;"
           L" const sync = () => {"
           L"  const on = video || doc;"
           L"  if (on === shown) return;"
           L"  shown = on;"
           L"  try { post(tag + (on ? 'p' : 'q')); } catch (e) {}"
           L" };"
           L" const moved = on => e => { if (!e.isTrusted) return; video = on; try { post(tag + (on ? 'v' : 'w')); } catch (x) {} sync(); };"
           L" try { addEventListener('enterpictureinpicture', moved(true), true); } catch (e) {}"
           L" try { addEventListener('leavepictureinpicture', moved(false), true); } catch (e) {}"
           L" const uaGet = (describe(Navigator.prototype, 'userActivation') || {}).get;"
           L" const activeGet = (describe(globalThis.UserActivation ? UserActivation.prototype : {}, 'isActive') || {}).get;"
           L" const active = () => apply(activeGet, apply(uaGet, navigator, []), []) === true;"
           L" try {"
           L"  const proto = globalThis.DocumentPictureInPicture && globalThis.DocumentPictureInPicture.prototype;"
           L"  const d = proto && describe(proto, 'requestWindow');"
           L"  const orig = d && d.value;"
           L"  if (typeof orig === 'function') {"
           L"   const f = stand(orig, (self, args) => {"
           L"    let armed = false, r;"
           L"    try { if (active()) { armed = true; post(tag + 'd'); } } catch (e) {}"
           L"    const settle = k => { if (armed) { armed = false; try { post(tag + k); } catch (e) {} } };"
           L"    try { r = apply(orig, self, args); } catch (e) { settle('y'); throw e; }"
           L"    try {"
           L"     apply(then, r, [pw => {"
           L"      settle('x');"
           L"      try {"
           L"       if (!pw) return;"
           L"       doc = true; sync();"
           L"       pw.addEventListener('pagehide', () => { doc = false; sync(); });"
           L"      } catch (e) {}"
           L"     }, () => { settle('y'); }]);"
           L"    } catch (e) { settle('y'); }"
           L"    return r;"
           L"   });"
           L"   define(proto, 'requestWindow', { value: f, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable });"
           L"  }"
           L" } catch (e) {}"
           L" try { addEventListener('input', e => { if (!e.isTrusted) return; flag('e'); try { if (names) names(e); } catch (x) {} }, true); } catch (e) {}"
           L" const key = getter('KeyboardEvent', 'key'), repeat = getter('KeyboardEvent', 'repeat'), pointer = getter('PointerEvent', 'pointerType');"
           L" const pressed = counts => e => { try { if (e.isTrusted && counts(e)) { post(tag + 'g'); if (names) names(e); } } catch (x) {} };"
           L" try {"
           L"  addEventListener('mousedown', pressed(() => true), true);"
           L"  addEventListener('pointerup', pressed(e => apply(pointer, e, []) !== 'mouse'), true);"
           L"  const onKey = pressed(e => apply(key, e, []) !== 'Escape' && !apply(repeat, e, []));"
           L"  addEventListener('keydown', e => { try { if (taken && e.isTrusted && taken(e)) return; } catch (x) {} onKey(e); }, true);"
           L" } catch (e) {}"
           + (names ? NAMES_SCRIPT : L"") +
           // The function of the script for the volume (volume_script.h) is kept here: the first that is given.
           L" let volume = null;"
           L" return (s, f) => { if (s === 'volume') return volume = volume || f || null; if (s === '" + std::wstring(STOP_CAMERA) + L"') quit('video'); else if (s === '" + std::wstring(STOP_MICROPHONE) + L"') quit('audio'); else if (told) told(s); };"
           L"})();";
}

// Tells whether the page used Ctrl+K, Ctrl+S or F1: one keydown function, on window in the capture phase
// (first in the path, so a page's stopPropagation cannot hide the key) and again in the
// bubble phase, where it only notes that the key got there. Once the page's own handlers
// have run (setTimeout 0) it posts H (default prevented), U (reached the end, not
// prevented) or S (stopped on its way, not prevented): one letter, nothing else, and only for a trusted
// Ctrl+K, Ctrl+S or F1. It runs in every frame; the key goes to the focused one. Nothing runs between
// keys. Every function and getter it calls is taken when the script starts, which is
// before any script of the document (also in a child frame, about:blank ones included:
// the engine makes the document and runs the script before the parent can reach it), and
// is called through that Reflect.apply, never through a method looked up later such as
// bind, call or toLowerCase; a page that changes a prototype afterwards changes nothing
// here. The nonce stays in the closure and goes only to the engine's own postMessage.
// It is the last of the scripts, so it also takes chrome.webview away from a web page, and the postMessage in it: a page
// that calls it without end would hold up every window of goodnet, whose thread gets each message, and Edge has no such
// name, so a page would know that it is not in Edge. A window without it (a document that replaced the first, empty one of
// a frame, in the same window) is left alone by every script, so none starts on top of what a page did to the window.
// KEY_SCRIPT_RUNS of browser_window.iyi knows by the same that the script has the keys.
std::wstring key_script(const std::wstring& nonce) {
    return L"(() => {"
           L" 'use strict';"
           L" const w = window.chrome && window.chrome.webview;"
           L" if (!w) return;"
           L" const apply = Reflect.apply;"
           L" const post = w.postMessage;"
           L" if (location.protocol !== 'goodnet:') {"
           L"  for (let o = w; o && o !== Object.prototype; o = Object.getPrototypeOf(o)) {"
           L"   for (const k of ['postMessage', 'postMessageWithAdditionalObjects']) {"
           L"    if (Object.getOwnPropertyDescriptor(o, k)) Object.defineProperty(o, k, { value: () => {}, writable: true, configurable: true });"
           L"   }"
           L"  }"
           L"  Reflect.deleteProperty(window.chrome, 'webview');"
           L" }"
           L" const later = setTimeout;"
           L" const Key = KeyboardEvent;"
           L" const has = Function.prototype[Symbol.hasInstance];"
           L" const get = (C, k) => Object.getOwnPropertyDescriptor(C.prototype, k).get;"
           L" const ctrl = get(Key, 'ctrlKey'), shift = get(Key, 'shiftKey'), alt = get(Key, 'altKey'), meta = get(Key, 'metaKey');"
           L" const repeat = get(Key, 'repeat'), name = get(Key, 'key'), prevented = get(Event, 'defaultPrevented');"
           L" const tag = 'goodnet-key:" + nonce + L":';"
           L" let current = null, reached = false;"
           L" const note = e => {"
           L"  if (e === current) { reached = true; return; }"
           L"  try {"
           L"   if (!e.isTrusted || !apply(has, Key, [e]) || apply(shift, e, []) || apply(alt, e, []) || apply(meta, e, []) || apply(repeat, e, [])) return;"
           L"   const k = apply(name, e, []);"
           L"   if (k === 'F1' ? apply(ctrl, e, []) : ((k !== 'k' && k !== 'K' && k !== 's' && k !== 'S') || !apply(ctrl, e, []))) return;"
           L"   current = e;"
           L"   reached = false;"
           L"   apply(later, window, [() => {"
           L"    if (current !== e) return;"
           L"    current = null;"
           L"    try { apply(post, w, [tag + (apply(prevented, e, []) ? 'H' : reached ? 'U' : 'S')]); } catch (x) {}"
           L"   }, 0]);"
           L"  } catch (x) {}"
           L" };"
           L" addEventListener('keydown', note, true);"
           L" addEventListener('keydown', note, false);"
           L"})();";
}

const wchar_t CLICK_PREFIX[] = L"goodnet-click:";
const wchar_t PAPER_PREFIX[] = L"goodnet-paper:";

// 32 hex digits from the system's random source; empty if it fails.
std::wstring make_nonce() {
    std::wstring s;
    for (int i = 0; i < 4; i++) {
        unsigned int r = 0;
        if (rand_s(&r) != 0) return L"";
        wchar_t part[9];
        swprintf(part, 9, L"%08x", r);
        s += part;
    }
    return s;
}

// A click report "goodnet-click:<nonce>:<button>:<ctrl><shift>": the middle button or
// Ctrl, without Shift, asks for a background tab, and the left one (or Enter) with Shift
// alone for a look at the link. Any other message is not ours, nor is a report without
// the view's nonce (the page's own).
void click_reported(wv_view* v, const wchar_t* s) {
    size_t n = wcslen(CLICK_PREFIX);
    if (v->nonce.empty() || wcsncmp(s, CLICK_PREFIX, n) != 0) return;
    s += n;
    if (wcsncmp(s, v->nonce.c_str(), v->nonce.size()) != 0 || s[v->nonce.size()] != L':') return;
    const wchar_t* r = s + v->nonce.size() + 1;
    if (r[0] < L'0' || r[0] > L'9' || r[1] != L':' || !r[2] || !r[3] || r[4]) return;
    bool middle = r[0] == L'1';
    bool ctrl = r[2] == L'1';
    bool shift = r[3] == L'1';
    v->click_at = GetTickCount64();
    v->click_background = (middle || ctrl) && !shift;
    v->click_shift = r[0] == L'0' && shift && !ctrl;
}

// Tells of a page that has something to read and paints no background: it counts on the browser's
// white under its black text. Asked once the document is parsed, once it is loaded, a moment after
// that for what its scripts add, and when it comes back from the engine's own cache. Every function and
// getter it calls is taken before a script of the page can put its own there, so the page does not notice.
std::wstring paper_script(const std::wstring& nonce) {
    return L"(() => {"
           L" 'use strict';"
           L" const w = window.chrome && window.chrome.webview;"
           L" if (!w || window !== window.top) return;"
           L" const post = w.postMessage.bind(w);"
           L" const tag = '" + std::wstring(PAPER_PREFIX) + nonce + L"';"
           L" const apply = Reflect.apply;"
           L" const get = (o, k) => Object.getOwnPropertyDescriptor(o, k).get;"
           L" const doc = document, body = get(Document.prototype, 'body'), root = get(Document.prototype, 'documentElement');"
           L" const text = get(HTMLElement.prototype, 'innerText'), style = getComputedStyle, value = CSSStyleDeclaration.prototype.getPropertyValue;"
           L" const trim = String.prototype.trim, ends = String.prototype.endsWith, later = setTimeout, kept = get(PageTransitionEvent.prototype, 'persisted');"
           L" let told = false;"
           L" const bare = e => { const s = apply(style, window, [e]);"
           L"  return apply(value, s, ['background-image']) === 'none' && apply(ends, apply(value, s, ['background-color']), [', 0)']); };"
           L" const look = () => {"
           L"  if (told) return;"
           L"  try {"
           L"   const b = apply(body, doc, []);"
           L"   if (b && bare(apply(root, doc, [])) && bare(b) && apply(trim, apply(text, b, []), []) !== '') { told = true; post(tag); }"
           L"  } catch (e) {}"
           L" };"
           L" addEventListener('DOMContentLoaded', look);"
           L" addEventListener('load', () => { look(); later(look, 1000); });"
           L" addEventListener('pageshow', e => { if (apply(kept, e, [])) { told = false; look(); } });"
           L"})();";
}

// The colour under the page, 0xRRGGBB: the one set, and white under a page that was told of
// by paper_script when the one set is dark.
uint32_t under_page(const wv_view* v) {
    BYTE r = static_cast<BYTE>(v->base >> 16), g = static_cast<BYTE>(v->base >> 8), b = static_cast<BYTE>(v->base);
    return v->paper && r * 299 + g * 587 + b * 114 < 128000 ? 0xFFFFFF : v->base & 0xFFFFFF;
}

// top (0xRRGGBBAA) over under (0xRRGGBB).
uint32_t over_colour(uint32_t top, uint32_t under) {
    uint32_t a = top & 0xFF, out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        uint32_t t = top >> (shift + 8) & 0xFF, u = under >> shift & 0xFF;
        out |= ((t * a + u * (255 - a) + 127) / 255) << shift;
    }
    return out;
}

// A look at the screen after a change, once the page is on it; the least time between two looks; between two that have to
// agree; and while a video plays, whose light may fall on the page's top.
const UINT TOP_LOOK_MS = 60, TOP_GAP_MS = 1000, TOP_AGAIN_MS = 150, TOP_VIDEO_MS = 2500, TOP_FILM_MS = 1000;
// How long after a full screen the page is given to be drawn in its place again.
const UINT TOP_REST_MS = 600;
// A picture may be drawn long after the script has told of the change, and then nothing tells of it: so the screen is looked at
// again, the last of these first; after a change without a picture only once.
const UINT TOP_LATE_MS[] = {1200, 350};

bool like_colour(uint32_t a, uint32_t b, int by) {
    if (a == wv_view::NO_COLOUR || b == wv_view::NO_COLOUR) return a == b;
    for (int shift = 0; shift < 24; shift += 8)
        if (std::abs(static_cast<int>(a >> shift & 0xFF) - static_cast<int>(b >> shift & 0xFF)) > by) return false;
    return true;
}

void tell_top(wv_view* v, uint32_t colour) {
    v->top_sent = colour;
    v->top_doubt = wv_view::NO_COLOUR;
    v->top_guess = false;
    send_later(v, WV_EVENT_TOP, static_cast<int32_t>(colour));
}

#ifdef WVSHIM_TEST
// Test hook: Windows takes this many ms longer to give a picture of the page.
std::atomic<int> test_top_late{0};
#endif

// Where the page's top edge is in its frame, in pixels: n of them from `from` on in the last row of w x h.
struct TopPlace {
    HWND frame = nullptr;
    int w = 0, h = 0, from = 0, n = 0;
    bool operator==(const TopPlace& o) const { return frame == o.frame && w == o.w && h == o.h && from == o.from && n == o.n; }
};

// False while the page is not on the screen.
bool top_place(wv_view* v, TopPlace& p) {
    BOOL shown = FALSE;
    RECT b{};
    HWND f = nullptr;
    if (FAILED(v->controller->get_IsVisible(&shown)) || !shown || FAILED(v->controller->get_Bounds(&b)) || FAILED(v->controller->get_ParentWindow(&f))) return false;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(f, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    HWND root = GetAncestor(f, GA_ROOT);
    // A window that Windows itself hides (another desktop) has its pages drawn all the same; a page on the move is hidden by goodnet.
    if (!IsWindowVisible(f) || IsIconic(root) || (cloaked & DWM_CLOAKED_APP)) return false;
    int dpi = GetDpiForWindow(f), edge = MulDiv(20, dpi, 96);
    p.frame = f;
    p.w = b.right;
    p.h = b.top + MulDiv(6, dpi, 96) + 1;
    p.from = b.left + edge;
    p.n = p.w - edge - p.from;
    return p.n >= 40;
}

// The colour most of the page's top edge has on the screen, as far below it as the script looks: the middle one of its row,
// but for what stands at the two ends. On any thread: Windows waits here for the page's own window, and a busy engine answers
// late, after some hundred milliseconds on a slow PC.
uint32_t top_on_screen(const TopPlace& p) {
#ifdef WVSHIM_TEST
    if (int late = test_top_late) Sleep(late);
#endif
    int w = p.w, h = p.h, from = p.from, n = p.n;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bm ? SelectObject(mem, bm) : nullptr;
    uint32_t colour = wv_view::NO_COLOUR;
    if (bm && PrintWindow(p.frame, mem, PW_RENDERFULLCONTENT)) {
        GdiFlush();
        const uint32_t* row = static_cast<const uint32_t*>(bits) + static_cast<size_t>(h - 1) * w + from;
        std::vector<BYTE> part(n);
        colour = 0;
        for (int shift = 0; shift < 24; shift += 8) {
            for (int x = 0; x < n; x++) part[x] = static_cast<BYTE>(row[x] >> shift);
            std::nth_element(part.begin(), part.begin() + n / 2, part.end());
            colour |= static_cast<uint32_t>(part[n / 2]) << shift;
        }
    }
    if (old) SelectObject(mem, old);
    if (bm) DeleteObject(bm);
    DeleteDC(mem);
    return colour;
}

void see_top(wv_view* v);
void saw_top(wv_view* v, uint32_t seen);

// The next look at the screen, no earlier than after the time given.
void look_top(wv_view* v, UINT ms, bool soon) {
    if (v->closing || !v->top_on || !v->top_told) return;
    ULONGLONG since = GetTickCount64() - v->top_looked;
    if (!soon && v->top_timer) return;
    if (!soon && since + ms < TOP_GAP_MS) ms = static_cast<UINT>(TOP_GAP_MS - since);
    ULONGLONG now = GetTickCount64();
    if (now + ms < v->top_rest) ms = static_cast<UINT>(v->top_rest - now);
    kill_timer(v->top_timer);
    std::shared_ptr<bool> alive = v->alive;
    v->top_timer = set_timer(ms, [v, alive] {
        if (!*alive) return;
        v->top_timer = 0;
        see_top(v);
    });
}

// What a person sees there comes before what the script says of it: a picture, light that a page lets fall on its header, a
// layer that takes no mouse are seen by no script. It counts once two looks agree on it, but where the script only guessed.
void see_top(wv_view* v) {
    if (v->closing || !v->top_on || !v->top_told) return;
    // What fills the screen is not the page's top edge; the look comes once it is over (add_ContainsFullScreenElementChanged).
    BOOL full = FALSE;
    if (SUCCEEDED(v->web->get_ContainsFullScreenElement(&full)) && full) return;
    if (v->top_looking) return look_top(v, TOP_AGAIN_MS, true);
    v->top_looked = GetTickCount64();
    TopPlace place;
    if (!top_place(v, place)) return saw_top(v, wv_view::NO_COLOUR);
    v->top_looking = true;
    std::shared_ptr<bool> alive = v->alive;
    try {
        std::thread([v, alive, place, turn = v->top_turn, home = poster] {
            uint32_t seen = top_on_screen(place);
            post_to(home, [v, alive, place, turn, seen] {
                if (!*alive) return;
                v->top_looking = false;
                if (v->closing || !v->top_on || !v->top_told || turn != v->top_turn) return;
                // Another tab stands in the frame by now, or the page has another size.
                TopPlace now;
                if (!top_place(v, now)) return saw_top(v, wv_view::NO_COLOUR);
                if (!(now == place)) return look_top(v, TOP_AGAIN_MS, true);
                saw_top(v, seen);
            });
        }).detach();
    } catch (...) {
        v->top_looking = false;
        saw_top(v, wv_view::NO_COLOUR);
    }
}

void saw_top(wv_view* v, uint32_t seen) {
    if (seen == wv_view::NO_COLOUR) {
        if (v->top_guess) tell_top(v, v->top_word);
        return;
    }
    if (like_colour(seen, v->top_word, 12)) seen = v->top_word;
    // A film right at the top, with its cuts: the toolbar goes halfway to each picture, and does not jump with them.
    bool film = v->top_video && v->top_picture;
    if (film && !v->top_guess && v->top_sent != wv_view::NO_COLOUR) {
        uint32_t half = 0;
        for (int shift = 0; shift < 24; shift += 8) half |= ((seen >> shift & 0xFF) + (v->top_sent >> shift & 0xFF) + 1) / 2 << shift;
        if (!like_colour(half, v->top_sent, 5)) tell_top(v, half);
    } else if (v->top_guess || like_colour(seen, v->top_doubt, 10)) {
        if (!like_colour(seen, v->top_sent, 5)) tell_top(v, seen);
        v->top_guess = false;
        v->top_doubt = wv_view::NO_COLOUR;
    } else if (like_colour(seen, v->top_sent, 10)) {
        v->top_doubt = wv_view::NO_COLOUR;
    } else {
        v->top_doubt = seen;
        look_top(v, TOP_AGAIN_MS, true);
        return;
    }
    if (v->top_video) look_top(v, film ? TOP_FILM_MS : TOP_VIDEO_MS, true);
    else if (v->top_more > 0) look_top(v, TOP_LATE_MS[--v->top_more], true);
}

// Tells the host the colour at the page's top edge. A frame that covers it is known by its size.
void send_top(wv_view* v, bool guess = false) {
    if (!v->top_on || !v->top_told) return;
    v->top_turn++;
    uint32_t colour = over_colour(v->top, under_page(v));
    if (v->top_w > 0) {
        for (const auto& f : v->frames) {
            if (f->top_w == v->top_w && f->top_h == v->top_h) colour = over_colour(f->top, colour);
        }
    }
    v->top_word = colour;
    v->top_doubt = wv_view::NO_COLOUR;
    v->top_picture = guess;
    v->top_more = guess ? 2 : 1;
    if (guess) v->top_guess = true;
    else tell_top(v, colour);
    look_top(v, TOP_LOOK_MS, true);
}

// Gives the engine the colour under the page.
HRESULT put_base(wv_view* v) {
    ComPtr<ICoreWebView2Controller2> controller2;
    HRESULT hr = v->controller.As(&controller2);
    if (FAILED(hr)) return hr;
    uint32_t c = under_page(v);
    if ((v->top & 0xFF) != 0xFF) send_top(v);
    return controller2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{255, static_cast<BYTE>(c >> 16), static_cast<BYTE>(c >> 8), static_cast<BYTE>(c)});
}

// What the script of the page's top edge says (top_script.h), or that of a frame, without prefix and token.
void top_said(wv_view* v, const wchar_t* s, FrameHook* from) {
    wchar_t kind = *s;
    if (!kind) return;
    s++;
    if (!from && kind == L'S') {
        v->top_more = (std::max)(v->top_more, 1);
        return look_top(v, TOP_LOOK_MS, false);
    }
    if (!from && kind == L'V') {
        v->top_video = *s == L'1';
        return look_top(v, TOP_LOOK_MS, false);
    }
    if (from ? kind != L'D' : kind != L'C' && kind != L'c' && kind != L'F') return;
    int w = 0, h = 0;
    if (kind != L'C' && kind != L'c') {
        wchar_t* end = nullptr;
        w = static_cast<int>(wcstol(s, &end, 10));
        if (*end != L'x') return;
        h = static_cast<int>(wcstol(end + 1, &end, 10));
        if (*end != L':') return;
        s = end + 1;
    }
    if (wcslen(s) != 8 || wcsspn(s, L"0123456789abcdef") != 8) return;
    uint32_t colour = static_cast<uint32_t>(wcstoul(s, nullptr, 16));
    if (from) {
        from->top_w = w;
        from->top_h = h;
        from->top = colour;
        if (v->top_w > 0) send_top(v);
        return;
    }
    v->top = colour;
    v->top_w = w;
    v->top_h = h;
    v->top_told = true;
    send_top(v, kind == L'c');
}

void top_reported(wv_view* v, const wchar_t* s, FrameHook* from) {
    size_t n = wcslen(TOP_PREFIX), m = v->top_nonce.size();
    if (!v->top_on || wcsncmp(s, TOP_PREFIX, n) != 0) return;
    s += n;
    if (wcsncmp(s, v->top_nonce.c_str(), m) != 0 || s[m] != L':') return;
    top_said(v, s + m + 1, from);
}

// The script of wv_watch_script and how its messages begin.
std::wstring watch_text, watch_tag;

HRESULT add_watch(wv_view* v) {
    if (watch_text.empty()) return E_FAIL;
    v->watch_early = true;
    std::shared_ptr<bool> alive = v->alive;
    return v->web->AddScriptToExecuteOnDocumentCreated(
        watch_text.c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [v, alive](HRESULT, LPCWSTR id) -> HRESULT {
                if (!*alive || v->closing || !id) return S_OK;
                if (v->watch_on && v->watch_script_id.empty()) v->watch_script_id = id;
                else v->web->RemoveScriptToExecuteOnDocumentCreated(id);
                return S_OK;
            }).Get());
}

HRESULT add_key_script(wv_view* v);

// The key script must come after the watch script, as after add_top. While its id is not known yet, its answer does this.
void put_watch_first(wv_view* v) {
    if (!v->watch_on || v->watch_early || v->key_script_id.empty() || FAILED(add_watch(v))) return;
    v->web->RemoveScriptToExecuteOnDocumentCreated(v->key_script_id.c_str());
    v->key_script_id.clear();
    add_key_script(v);
}

void watch_reported(wv_view* v, const wchar_t* s) {
    if (!v->watch_on || watch_tag.empty() || wcsncmp(s, watch_tag.c_str(), watch_tag.size()) != 0) return;
    s += watch_tag.size();
    if (wcslen(s) <= CONTENT_MESSAGE_UNITS) send_later_text(v, WV_EVENT_KEPT, 0, s);
}

HRESULT add_key_script(wv_view* v) {
    std::shared_ptr<bool> alive = v->alive;
    return v->web->AddScriptToExecuteOnDocumentCreated(
        key_script(v->key_nonce).c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [v, alive](HRESULT, LPCWSTR id) -> HRESULT {
                if (!*alive || !id) return S_OK;
                v->key_script_id = id;
                if (!v->closing) put_watch_first(v);
                return S_OK;
            }).Get());
}

// Whether the views tell the colour at the top edge of their pages (wv_watch_top).
bool top_wanted = false;

// Gives the next documents of the view the script of the top edge. The key script must come after it, as that one takes
// the way to the host away from the page and from every script after it.
HRESULT add_top(wv_view* v) {
    if (v->top_nonce.empty()) v->top_nonce = make_nonce();
    if (v->top_nonce.empty()) return E_FAIL;
    v->top_on = true;
    std::shared_ptr<bool> alive = v->alive;
    return v->web->AddScriptToExecuteOnDocumentCreated(
        top_script(v->top_nonce).c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [v, alive](HRESULT, LPCWSTR id) -> HRESULT {
                if (!*alive || v->closing || !id) return S_OK;
                if (v->top_on && v->top_script_id.empty()) v->top_script_id = id;
                else v->web->RemoveScriptToExecuteOnDocumentCreated(id);
                return S_OK;
            }).Get());
}

// The views' pages begin to tell the colour at their top edge while they are there already. They cannot post any more:
// the document shown is asked once.
void start_top(wv_view* v) {
    if (!v->top_ok || v->top_on || FAILED(add_top(v))) return;
    if (!v->key_script_id.empty()) {
        v->web->RemoveScriptToExecuteOnDocumentCreated(v->key_script_id.c_str());
        v->key_script_id.clear();
        add_key_script(v);
    }
    std::shared_ptr<bool> alive = v->alive;
    ULONGLONG document = v->committed_at;
    v->web->ExecuteScript(
        top_script(v->top_nonce, true).c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [v, alive, document](HRESULT, LPCWSTR json) -> HRESULT {
                if (!*alive || v->closing || !v->top_on || !json || v->committed_at != document) return S_OK;
                std::wstring s = json;
                if (s.size() > 2 && s.front() == L'"' && s.back() == L'"') top_said(v, s.substr(1, s.size() - 2).c_str(), nullptr);
                return S_OK;
            }).Get());
}

void stop_top(wv_view* v) {
    v->top_on = v->top_told = false;
    v->top_turn++;
    v->top_sent = wv_view::NO_COLOUR;
    if (v->top_script_id.empty()) return;
    v->web->RemoveScriptToExecuteOnDocumentCreated(v->top_script_id.c_str());
    v->top_script_id.clear();
}

void paper_reported(wv_view* v, const wchar_t* s) {
    size_t n = wcslen(PAPER_PREFIX);
    if (v->paper || v->nonce.empty() || wcsncmp(s, PAPER_PREFIX, n) != 0 || v->nonce != s + n) return;
    v->paper = true;
    put_base(v);
}

// Whether a request now asks for a background tab (see wv_new_window). The live keys
// are read only while the view's window is in front: otherwise they belong to another app.
int32_t background_request(wv_view* v) {
    if (v->click_at && GetTickCount64() - v->click_at <= 1000) return v->click_background ? 1 : 0;
    HWND parent = nullptr;
    v->controller->get_ParentWindow(&parent);
    HWND root = parent ? GetAncestor(parent, GA_ROOT) : nullptr;
    if (!root || GetForegroundWindow() != root) return 0;
    return GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) >= 0 ? 1 : 0;
}

// Whether the user asks for a look at the link (wv_new_window, shift): by the page's last click, else, as for one in a
// frame, by the live keys. An agent's press is no wish of the user's.
int32_t shift_request(wv_view* v) {
    ULONGLONG now = GetTickCount64();
    if (v->agent_pressed || (v->agent_presses > 0 && now - v->agent_press_at < AGENT_PRESS_MS)) return 0;
    if (v->click_at && now - v->click_at <= 1000) return v->click_shift ? 1 : 0;
    HWND parent = nullptr;
    v->controller->get_ParentWindow(&parent);
    HWND root = parent ? GetAncestor(parent, GA_ROOT) : nullptr;
    if (!root || GetForegroundWindow() != root) return 0;
    return GetKeyState(VK_SHIFT) < 0 && GetKeyState(VK_CONTROL) >= 0 ? 1 : 0;
}

// The page's activation from goodnet's own user gesture lasts this long, in milliseconds: in that
// time a page timer could open a window or ask for fullscreen, so both are refused (see
// wv_devtools_call and gesture_held). It ends early when the user presses something in the page.
const ULONGLONG GESTURE_HOLD_MS = 5000;

// Whether the view is in that hold: goodnet's gesture was sent to its page less than
// GESTURE_HOLD_MS ago, and the user has pressed nothing in the page since.
bool gesture_held(const wv_view* v) {
    return GetTickCount64() < v->gesture_until;
}

// The text that follows key in a DevTools answer, up to the next quote, comma or brace; "" when key
// is not there.
std::string devtools_field(const std::string& json, const std::string& key) {
    size_t at = json.find(key);
    if (at == std::string::npos) return "";
    at += key.size();
    size_t end = at;
    while (end < json.size() && json[end] != '"' && json[end] != ',' && json[end] != '}') end++;
    return json.substr(at, end - at);
}

// Leaves the fullscreen a page entered within a hold. The exit runs in an isolated world of the
// page's main frame, so a page that wraps document.exitFullscreen in its own world does not see it.
void leave_fullscreen(wv_view* v) {
    std::shared_ptr<bool> alive = v->alive;
    auto frame = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
        [v, alive](HRESULT hr, LPCWSTR tree) -> HRESULT {
            if (!*alive || FAILED(hr) || !v->web) return S_OK;
            std::string json = to_utf8(tree);
            size_t at = json.find("\"frame\":{");
            std::string id = at == std::string::npos ? "" : devtools_field(json.substr(at), "\"id\":\"");
            if (id.empty()) return S_OK;
            std::wstring params = L"{\"frameId\":\"" + std::wstring(id.begin(), id.end()) + L"\",\"worldName\":\"goodnet full screen\"}";
            auto world = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [v, alive](HRESULT hr2, LPCWSTR made) -> HRESULT {
                    if (!*alive || FAILED(hr2) || !v->web) return S_OK;
                    std::string ctx = devtools_field(to_utf8(made), "\"executionContextId\":");
                    if (ctx.empty()) return S_OK;
                    std::wstring eval = L"{\"expression\":\"(() => { if (document.fullscreenElement) document.exitFullscreen().catch(() => {}); })()\",\"contextId\":" +
                        std::wstring(ctx.begin(), ctx.end()) + L"}";
                    auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });
                    v->web->CallDevToolsProtocolMethod(L"Runtime.evaluate", eval.c_str(), done.Get());
                    return S_OK;
                });
            v->web->CallDevToolsProtocolMethod(L"Page.createIsolatedWorld", params.c_str(), world.Get());
            return S_OK;
        });
    v->web->CallDevToolsProtocolMethod(L"Page.getFrameTree", L"{}", frame.Get());
}

// Holds the request by its deferral and posts it; the host answers from the message loop.
void window_requested(wv_view* v, ICoreWebView2NewWindowRequestedEventArgs* args) {
    // A navigation is starting: the page that asks is on its way out, and answering the
    // request after the new document commits could end the browser process.
    if (v->nav_open) {
        args->put_Handled(TRUE);
        return;
    }
    HeldWindow w;
    w.args = args;
    LPWSTR uri = nullptr;
    if (FAILED(args->GetDeferral(&w.deferral)) || FAILED(args->get_Uri(&uri))) {
        CoTaskMemFree(uri);
        args->put_Handled(TRUE);
        if (w.deferral) w.deferral->Complete();
        return;
    }
    wv_new_window& info = w.info;
    BOOL user = FALSE;
    args->get_IsUserInitiated(&user);
    info.user_initiated = user ? 1 : 0;
    ComPtr<ICoreWebView2WindowFeatures> f;
    if (SUCCEEDED(args->get_WindowFeatures(&f)) && f) {
        BOOL position = FALSE, size = FALSE, toolbar = TRUE;
        UINT32 left = 0, top = 0, width = 0, height = 0;
        f->get_HasPosition(&position);
        f->get_HasSize(&size);
        f->get_Left(&left);
        f->get_Top(&top);
        f->get_Width(&width);
        f->get_Height(&height);
        f->get_ShouldDisplayToolbar(&toolbar);
        info.has_position = position ? 1 : 0;
        info.has_size = size ? 1 : 0;
        // A negative position arrives wrapped around.
        info.x = static_cast<int32_t>(left);
        info.y = static_cast<int32_t>(top);
        info.w = static_cast<int32_t>(width);
        info.h = static_cast<int32_t>(height);
        // Chromium hides the toolbar as soon as any window feature is given.
        info.popup = toolbar ? 0 : 1;
    }
    info.background = background_request(v);
    info.shift = shift_request(v);
    // A picture in picture window of the document, which arrives as a plain about:blank
    // window with no features (nothing in the request tells it from a page's own
    // window.open('about:blank')); the page's script said it asked for it. Only the first
    // such request is let through; with a second it is unclear which one was the picture's,
    // so the rest take the route of any window and the answer closes the one let through.
    info.pip = 0;
    if (v->pip_armed_at && v->pip_before_valid && GetTickCount64() - v->pip_armed_at <= PIP_ARM_MS && info.user_initiated &&
        !info.has_size && !info.has_position && !info.popup && wcscmp(uri, L"about:blank") == 0 && ++v->pip_matches == 1) {
        info.pip = 1;
        v->pip_passed = true;
        if (std::find(pip_waiting.begin(), pip_waiting.end(), v) == pip_waiting.end()) pip_waiting.push_back(v);
    }
    int32_t id = ++v->last_window;
    v->windows.emplace(id, w);
    // Not posted, the host would never answer it and the page would wait for good.
    if (!send_later_text(v, WV_EVENT_NEW_WINDOW, id, uri)) {
        block_window(v->windows[id]);
        v->windows.erase(id);
    }
    CoTaskMemFree(uri);
}

// An icon is used only up to these sizes; a bigger one is ignored.
const UINT FAVICON_MAX_SIDE = 256;
const size_t FAVICON_MAX_BYTES = 1024 * 1024;
// An icon a site declares for home screens may be this large.
const UINT SITE_ICON_MAX_SIDE = 512;
// An SVG icon is a few KB; one over this is not drawn.
const size_t SVG_MAX_BYTES = 256 * 1024;

// Reads the stream whole, up to FAVICON_MAX_BYTES; false when it holds more.
bool read_stream(IStream* stream, std::vector<BYTE>& bytes) {
    BYTE chunk[8192];
    for (;;) {
        ULONG got = 0;
        HRESULT hr = stream->Read(chunk, sizeof chunk, &got);
        if (FAILED(hr)) return false;
        if (got == 0) return true;
        if (bytes.size() + got > FAVICON_MAX_BYTES) return false;
        bytes.insert(bytes.end(), chunk, chunk + got);
        if (hr == S_FALSE) return true;
    }
}

// Whether a file begins as one of the kinds of image a site's icon is. Windows would take any kind it has a decoder
// for (TIFF, camera files and what other programs added), and these bytes are a web site's own, read in goodnet's
// process and not in the engine's sandbox.
bool icon_kind(const std::vector<BYTE>& b) {
    auto at = [&b](size_t from, const char* text, size_t n) { return b.size() >= from + n && memcmp(b.data() + from, text, n) == 0; };
    return at(0, "\x89PNG\r\n\x1a\n", 8) || at(0, "\0\0\1\0", 4) || at(0, "GIF8", 4) || at(0, "\xFF\xD8\xFF", 3) || at(0, "BM", 2) ||
           (at(0, "RIFF", 4) && at(8, "WEBP", 4));
}

// Decodes an image into premultiplied BGRA, fitted inside a square and centred, the rest transparent. The square's
// side is the image's longer one, at most most: a small image is never enlarged here, as that only blurs it.
// Of a file with several images (an .ico) the one of just that size is taken, else the smallest of twice it or more, else
// the largest, as shrinking by a little blurs; one with a side over cap is not used. Returns the side, 0 for no image at
// all, -1 for one that cannot be used.
int32_t decode_favicon(IStream* stream, int32_t most, std::vector<uint32_t>& out, UINT cap = FAVICON_MAX_SIDE) {
    if (!stream) return 0;
    std::vector<BYTE> bytes;
    if (!read_stream(stream, bytes)) return -1;
    if (bytes.empty()) return 0;
    if (!icon_kind(bytes)) return -1;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return -1;
    ComPtr<IWICStream> memory;
    if (FAILED(factory->CreateStream(&memory)) ||
        FAILED(memory->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size())))) {
        return -1;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0, frames = 0;
    if (FAILED(factory->CreateDecoderFromStream(memory.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrameCount(&frames))) {
        return -1;
    }
    for (UINT i = 0; i < std::min<UINT>(frames, 32); i++) {
        ComPtr<IWICBitmapFrameDecode> next;
        UINT nw = 0, nh = 0;
        if (FAILED(decoder->GetFrame(i, &next)) || FAILED(next->GetSize(&nw, &nh))) continue;
        if (nw == 0 || nh == 0 || nw > cap || nh > cap) continue;
        UINT side = std::max<UINT>(nw, nh), had = std::max<UINT>(w, h), want = static_cast<UINT>(most);
        auto place = [want](UINT n) { return n == want ? 0 : n >= 2 * want ? n : 100000 - n; };
        if (had && place(side) >= place(had)) continue;
        frame = next;
        w = nw;
        h = nh;
    }
    if (!frame) return -1;
    int32_t size = std::min<int32_t>(most, static_cast<int32_t>(std::max<UINT>(w, h)));
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return -1;
    }
    double scale = std::fmin(static_cast<double>(size) / w, static_cast<double>(size) / h);
    UINT dw = std::max<UINT>(1, static_cast<UINT>(std::lround(w * scale)));
    UINT dh = std::max<UINT>(1, static_cast<UINT>(std::lround(h * scale)));
    if (dw > static_cast<UINT>(size)) dw = size;
    if (dh > static_cast<UINT>(size)) dh = size;
    ComPtr<IWICBitmapSource> source = converter;
    ComPtr<IWICBitmapScaler> scaler;
    if (dw != w || dh != h) {
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(converter.Get(), dw, dh, WICBitmapInterpolationModeFant))) {
            return -1;
        }
        source = scaler;
    }
    std::vector<uint32_t> pixels(static_cast<size_t>(dw) * dh);
    if (FAILED(source->CopyPixels(nullptr, dw * 4, static_cast<UINT>(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data())))) {
        return -1;
    }
    out.assign(static_cast<size_t>(size) * size, 0);
    UINT ox = (size - dw) / 2, oy = (size - dh) / 2;
    for (UINT y = 0; y < dh; y++) {
        memcpy(&out[static_cast<size_t>(oy + y) * size + ox], &pixels[static_cast<size_t>(y) * dw], dw * sizeof(uint32_t));
    }
    return size;
}

// Reads a whole stream, up to limit bytes; false when it holds more or cannot be read.
bool read_all(IStream* stream, std::vector<BYTE>& bytes, size_t limit) {
    BYTE chunk[65536];
    for (;;) {
        ULONG got = 0;
        HRESULT hr = stream->Read(chunk, sizeof chunk, &got);
        if (FAILED(hr)) return false;
        if (got == 0) return true;
        if (bytes.size() + got > limit) return false;
        bytes.insert(bytes.end(), chunk, chunk + got);
        if (hr == S_FALSE) return true;
    }
}

// Encodes pixels into the file at tmp: a PNG (format 0) or a JPEG (1). The file is closed when this returns.
HRESULT encode_image_file(IWICImagingFactory* factory, const std::wstring& tmp, const uint32_t* px, UINT w, UINT h, int32_t format) {
    const bool jpeg = format == 1;
    const GUID target = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    HRESULT hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(tmp.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = factory->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, &props);
    if (SUCCEEDED(hr)) hr = frame->Initialize(props.Get());
    if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
    GUID fmt = target;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&fmt);
    if (SUCCEEDED(hr)) hr = factory->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, w * h * 4, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)), &bitmap);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(bitmap.Get(), target, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = frame->WriteSource(converter.Get(), nullptr);
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    return hr;
}

// Writes the pixels as an image file at path: a copy beside it first, which then replaces path. The
// copy's name is unique to the write, so two writes of one path never share it. The replacement is not
// forced to the disk (a wait of several ms a file): these pictures can be made again, and a reader checks them.
HRESULT write_image_file(const std::wstring& path, const uint32_t* px, UINT w, UINT h, int32_t format) {
    if (!px || w == 0 || h == 0 || w > 4096 || h > 4096) return E_INVALIDARG;
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;
    static std::atomic<unsigned long long> writes{0};
    std::wstring tmp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++writes) + L".tmp";
    hr = encode_image_file(factory.Get(), tmp, px, w, h, format);
    // A virus scanner opens a file as soon as it is written, and the move fails for that moment: it is tried
    // again after short waits, 200 ms in all.
    for (DWORD wait : {10, 20, 40, 60, 70, 0}) {
        if (FAILED(hr) || MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) break;
        DWORD error = GetLastError();
        bool held = error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
        if (!held || wait == 0) {
            hr = HRESULT_FROM_WIN32(error);
            break;
        }
        Sleep(wait);
    }
    if (FAILED(hr)) DeleteFileW(tmp.c_str());
    return hr;
}

// Decodes the image file at path as premultiplied BGRA into out; w and h are its size. False when it
// is not an image, or holds more than capacity pixels.
bool read_image_file(const std::wstring& path, std::vector<uint32_t>& out, UINT& w, UINT& h, size_t capacity) {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h))) {
        return false;
    }
    if (w == 0 || h == 0 || static_cast<size_t>(w) * h > capacity) return false;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return false;
    }
    out.assign(static_cast<size_t>(w) * h, 0);
    return SUCCEEDED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.size() * 4), reinterpret_cast<BYTE*>(out.data())));
}

// A navigation id as NAV_START and NAV_DONE carry it: its low 30 bits.
int32_t nav_id(UINT64 id) {
    return static_cast<int32_t>(id & 0x3FFFFFFF);
}

// The zoom factor in thousandths, as ZOOM carries it.
int32_t per_mille(double factor) {
    return static_cast<int32_t>(factor * 1000.0 + 0.5);
}

int32_t held_modifiers() {
    int32_t m = 0;
    if (GetKeyState(VK_CONTROL) < 0) m |= WV_MOD_CTRL;
    if (GetKeyState(VK_SHIFT) < 0) m |= WV_MOD_SHIFT;
    if (GetKeyState(VK_MENU) < 0) m |= WV_MOD_ALT;
    return m;
}

// The table entry for vk with exactly these modifiers, or 0.
int32_t find_key(const wv_view* v, UINT vk, int32_t mods) {
    for (int32_t e : v->keys) {
        if (static_cast<UINT>(e & 0xFFFF) == vk && ((e >> 16) & 7) == mods) return e;
    }
    return 0;
}

#ifdef WVSHIM_TEST
// What plus_key hears of the layout in place of Windows' answers: whether it has a + key, and what types + and =.
bool g_layout_set = false;
bool g_layout_plus = true;
SHORT g_layout_keys[2] = {-1, -1};
#endif

// Some layouts (Turkish) have no key of their own for + and =, which is VK_OEM_PLUS on the others: there the key that
// types one of them, with the Shift it takes, stands for it. Any other key is itself.
UINT plus_key(UINT vk, int32_t mods) {
    if ((mods & ~WV_MOD_SHIFT) != WV_MOD_CTRL) return vk;
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetFocus(), nullptr));
    bool own = MapVirtualKeyExW(VK_OEM_PLUS, MAPVK_VK_TO_VSC, layout) != 0;
    SHORT keys[2] = {VkKeyScanExW(L'+', layout), VkKeyScanExW(L'=', layout)};
#ifdef WVSHIM_TEST
    if (g_layout_set) {
        own = g_layout_plus;
        std::copy(g_layout_keys, g_layout_keys + 2, keys);
    }
#endif
    if (own) return vk;
    for (SHORT k : keys) {
        if (k != -1 && LOBYTE(k) == vk && HIBYTE(k) == ((mods & WV_MOD_SHIFT) ? 1 : 0)) return VK_OEM_PLUS;
    }
    return vk;
}

// Alt going down or up. Returns the table entry for a lone Alt on its release, or 0.
int32_t alt_key(wv_view* v, bool down, bool was_down, int32_t mods) {
    if (down) {
        if (!was_down) v->alt_alone = (mods & ~WV_MOD_ALT) == 0;
        return 0;
    }
    bool alone = v->alt_alone;
    v->alt_alone = false;
    return alone ? find_key(v, VK_MENU, 0) : 0;
}

// The page gained or lost the focus: an Alt pressed before is not a lone Alt any more
// (Alt+Tab back to the page would otherwise open the menu on the release).
void focus_changed(wv_view* v) {
    v->alt_alone = false;
}

// What one key event of the page means: true when the shim keeps it from the page. Ctrl+K,
// Ctrl+S and F1 alone, not repeated, go to the page, which says whether it used them (key_script).
bool accelerator_step(wv_view* v, UINT vk, bool down, bool was_down, int32_t mods, bool win) {
    if (names_key(v, vk, down, mods, win)) return true;
    if (vk == VK_MENU) {
        int32_t e = alt_key(v, down, was_down, mods);
        if (e) send_later(v, WV_EVENT_ACCELERATOR, (e >> 24) & 0x7F);
        return e != 0;
    }
    if (!down) return false;
    v->alt_alone = false;
    if (vk == VK_CONTROL && !was_down && mods == WV_MOD_CTRL && !win) send_later(v, WV_EVENT_CTRL_DOWN, 0);
    int32_t e = find_key(v, vk, mods);
    if (!e) e = find_key(v, plus_key(vk, mods), mods);
    if (!e) {
        if (!win && !was_down && (((vk == 'K' || vk == 'S') && mods == WV_MOD_CTRL) || (vk == VK_F1 && mods == 0))) key_pressed(v, vk);
        return false;
    }
    if (!was_down || ((e >> 16) & WV_MOD_REPEAT)) send_later(v, WV_EVENT_ACCELERATOR, (e >> 24) & 0x7F);
    return true;
}

// Runs synchronously inside WebView2's key handling: it only decides whether the page
// keeps the key, and posts the command.
void accelerator_key(wv_view* v, ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
    COREWEBVIEW2_KEY_EVENT_KIND kind;
    UINT vk = 0;
    COREWEBVIEW2_PHYSICAL_KEY_STATUS status{};
    if (FAILED(args->get_KeyEventKind(&kind)) || FAILED(args->get_VirtualKey(&vk)) ||
        FAILED(args->get_PhysicalKeyStatus(&status))) {
        return;
    }
    bool down = kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN;
    bool win = GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0;
    bool kept = accelerator_step(v, vk, down, status.WasKeyDown != 0, held_modifiers(), win);
    if (kept) args->put_Handled(TRUE);
#ifdef WVSHIM_TEST
    v->keys_seen.push_back(static_cast<int32_t>(vk & 0xFF) | held_modifiers() << 8 | (down ? 1 << 16 : 0) | (status.WasKeyDown ? 1 << 17 : 0) | (kept ? 1 << 18 : 0));
#endif
}

// Deletes the files in a private environment's crash report folder. The engine can write
// the report a little after it tells of the failure, so a thread of its own looks every
// 50 ms for 5 s. It makes only file calls. One thread runs per folder; a new failure while
// it runs starts its 5 s again.
std::mutex g_scrub_lock;
std::map<std::wstring, ULONGLONG> g_scrub_until;

void scrub_reports(const std::wstring& dir) {
    {
        std::lock_guard<std::mutex> lock(g_scrub_lock);
        auto it = g_scrub_until.find(dir);
        if (it != g_scrub_until.end()) {
            it->second = GetTickCount64() + 5000;
            return;
        }
        g_scrub_until[dir] = GetTickCount64() + 5000;
    }
    try {
        std::thread([dir] {
            for (;;) {
                WIN32_FIND_DATAW data;
                HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &data);
                if (h != INVALID_HANDLE_VALUE) {
                    do {
                        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                        std::wstring path = dir + L"\\" + data.cFileName;
                        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
                        DeleteFileW(path.c_str());
                    } while (FindNextFileW(h, &data));
                    FindClose(h);
                }
                Sleep(50);
                std::lock_guard<std::mutex> lock(g_scrub_lock);
                if (GetTickCount64() >= g_scrub_until[dir]) {
                    g_scrub_until.erase(dir);
                    return;
                }
            }
        }).detach();
    } catch (...) {
        std::lock_guard<std::mutex> lock(g_scrub_lock);
        g_scrub_until.erase(dir);
    }
}

// A process of the view failed (see PROCESS_FAILED). With the browser gone, what is held
// is dropped without a call into the dead view; with only the page's process gone, it is
// answered as a cancel, as a navigation does, before anything new loads.
void process_failed(wv_view* v, ICoreWebView2ProcessFailedEventArgs* args) {
    COREWEBVIEW2_PROCESS_FAILED_KIND raw;
    if (FAILED(args->get_ProcessFailedKind(&raw))) return;
    int32_t kind = raw == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ? 0
                 : raw == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ? 1
                 : raw == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE ? 2 : 3;
    // A private view's crash reports go on every failure but a plain unresponsive page,
    // even while the view is closing.
    if (!v->crash_dir.empty() && kind != 2) {
        std::wstring dir = v->crash_dir;
        post([dir] { scrub_reports(dir); });
    }
    if (v->closing) return;
    if (kind <= 1) {
        v->probing = false;
        v->probe_nav = 0;
        v->nav_open = false;
        if (kind == 0) {
            v->dead = true;
            forget_profile(v);
            if (v->origin && v->origin->env_alive) drop_env_downloads(v->origin->env_alive);
            v->windows.clear();
            v->dialogs.clear();
            v->orphans.clear();
            v->permissions.clear();
            v->menus.clear();
        } else {
            block_windows(v);
            cancel_dialogs(v);
            cancel_permissions(v);
            cancel_menus(v);
        }
    } else if (raw == COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED) {
        cancel_frame_permissions(v, nullptr);
    }
    send_later(v, WV_EVENT_PROCESS_FAILED, kind);
}

HRESULT add_controller_handlers(wv_view* v) {
    HRESULT hr = v->controller->add_AcceleratorKeyPressed(
        Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [v](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
                if (!v->closing) accelerator_key(v, args);
                return S_OK;
            }).Get(),
        &v->accelerator);
    if (FAILED(hr)) return hr;
    hr = v->controller->add_GotFocus(
        Callback<ICoreWebView2FocusChangedEventHandler>(
            [v](ICoreWebView2Controller*, IUnknown*) -> HRESULT {
                focus_changed(v);
                send_later(v, WV_EVENT_FOCUS, 1);
                return S_OK;
            }).Get(),
        &v->got_focus);
    if (FAILED(hr)) return hr;
    hr = v->controller->add_LostFocus(
        Callback<ICoreWebView2FocusChangedEventHandler>(
            [v](ICoreWebView2Controller*, IUnknown*) -> HRESULT {
                focus_changed(v);
                send_later(v, WV_EVENT_FOCUS, 0);
                return S_OK;
            }).Get(),
        &v->lost_focus);
    if (FAILED(hr)) return hr;
    hr = v->controller->add_ZoomFactorChanged(
        Callback<ICoreWebView2ZoomFactorChangedEventHandler>(
            [v](ICoreWebView2Controller* controller, IUnknown*) -> HRESULT {
                double factor = 1.0;
                if (SUCCEEDED(controller->get_ZoomFactor(&factor))) send_later(v, WV_EVENT_ZOOM, per_mille(factor));
                return S_OK;
            }).Get(),
        &v->zoom);
    if (FAILED(hr)) return hr;
    return v->controller->add_MoveFocusRequested(
        Callback<ICoreWebView2MoveFocusRequestedEventHandler>(
            [v](ICoreWebView2Controller*, ICoreWebView2MoveFocusRequestedEventArgs* args) -> HRESULT {
                COREWEBVIEW2_MOVE_FOCUS_REASON reason;
                if (FAILED(args->get_Reason(&reason)) || reason == COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC) return S_OK;
                args->put_Handled(TRUE);
                send_later(v, WV_EVENT_TAB_OUT, reason == COREWEBVIEW2_MOVE_FOCUS_REASON_NEXT ? 1 : 0);
                return S_OK;
            }).Get(),
        &v->move_focus);
}

// What a navigation is, for the host's own list of places: one letter for its kind (n a
// new document, b back or forward, r reload), then p when the request carries a
// Content-Type (a form sent by POST), u when a user gesture started it, d when it is a
// redirect, a space and the address asked for (cut at 8192 units).
std::wstring nav_kind_text(ICoreWebView2NavigationStartingEventArgs* args) {
    std::wstring text = L"n";
    ComPtr<ICoreWebView2NavigationStartingEventArgs3> args3;
    COREWEBVIEW2_NAVIGATION_KIND kind = COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
    if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3))) && SUCCEEDED(args3->get_NavigationKind(&kind))) {
        if (kind == COREWEBVIEW2_NAVIGATION_KIND_BACK_OR_FORWARD) text = L"b";
        else if (kind == COREWEBVIEW2_NAVIGATION_KIND_RELOAD) text = L"r";
    }
    ComPtr<ICoreWebView2HttpRequestHeaders> headers;
    BOOL has = FALSE;
    if (SUCCEEDED(args->get_RequestHeaders(&headers)) && headers && SUCCEEDED(headers->Contains(L"Content-Type", &has)) && has) text += L"p";
    BOOL flag = FALSE;
    if (SUCCEEDED(args->get_IsUserInitiated(&flag)) && flag) text += L"u";
    flag = FALSE;
    if (SUCCEEDED(args->get_IsRedirected(&flag)) && flag) text += L"d";
    text += L" ";
    LPWSTR uri = nullptr;
    if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
        size_t n = wcslen(uri);
        if (n > 8192) {
            n = 8192;
            if (uri[n - 1] >= 0xD800 && uri[n - 1] < 0xDC00) --n;
        }
        text.append(uri, n);
    }
    CoTaskMemFree(uri);
    return text;
}

// The goodnet:// scheme (content_pages.h). The registration is the same for every environment; the
// rules that decide a navigation or an answer are made here, in the handler that sees it.
HRESULT register_content_scheme(ICoreWebView2EnvironmentOptions4* options) {
    auto scheme = Microsoft::WRL::Make<CoreWebView2CustomSchemeRegistration>(L"goodnet");
    if (!scheme) return E_OUTOFMEMORY;
    HRESULT hr = scheme->put_HasAuthorityComponent(TRUE);
    if (FAILED(hr)) return hr;
    ICoreWebView2CustomSchemeRegistration* list[] = {scheme.Get()};
    return options->SetCustomSchemeRegistrations(1, list);
}

// The addresses a page does not open: another browser's own pages (edge:, chrome:, devtools:) and
// the about: addresses other than about:blank and about:srcdoc, which WebView2 would turn into a
// blank page (about:blank#blocked).
bool browser_address(const wchar_t* uri) {
    auto starts = [uri](const wchar_t* prefix) { return _wcsnicmp(uri, prefix, wcslen(prefix)) == 0; };
    if (starts(L"edge:") || starts(L"chrome:") || starts(L"devtools:")) return true;
    if (starts(L"about:")) return _wcsicmp(uri, L"about:blank") != 0 && _wcsicmp(uri, L"about:srcdoc") != 0;
    return false;
}

// A new window for a goodnet:// address is refused unless the page that asks is a goodnet page; so
// is one for an address browser_address refuses.
bool content_window_refused(wv_view* v, ICoreWebView2NewWindowRequestedEventArgs* args) {
    LPWSTR uri = nullptr;
    bool refused = SUCCEEDED(args->get_Uri(&uri)) && uri && ((content_is_goodnet(uri) && !v->goodnet_committed) || browser_address(uri));
    CoTaskMemFree(uri);
    return refused;
}

// Sets the response of a request: the status and header block of reply, and its body when
// there is one. False when WebView2 cannot make the response.
// The context menu's texts are cut to this many units, and its items to this many, at each level.
const size_t MENU_TEXT_UNITS = 2048;
const size_t MENU_ITEMS = 200;
const int MENU_DEPTH = 2;

// A string the engine gave: copied, and freed.
std::wstring take_text(LPWSTR s) {
    std::wstring out = s ? s : L"";
    CoTaskMemFree(s);
    return out;
}

// A string as JSON, cut to MENU_TEXT_UNITS.
std::wstring json_text(std::wstring s) {
    if (s.size() > MENU_TEXT_UNITS) s = cut_units(s, MENU_TEXT_UNITS);
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') {
            out += L'\\';
            out += c;
        } else if (c < 0x20) {
            wchar_t buf[8];
            swprintf(buf, 8, L"\\u%04x", static_cast<unsigned>(c));
            out += buf;
        } else {
            out += c;
        }
    }
    return out + L"\"";
}

// A text the menu's target may have, as JSON: null when there is none (an empty text is none).
std::wstring json_maybe(const std::wstring& s) {
    return s.empty() ? L"null" : json_text(s);
}

// What the target has of one of its optional texts: 0 the link's address, 1 the link's text, 2 an image's
// address, 3 the selected text. Empty when it has none. The text is read whatever the engine's Has flag says:
// for an image it reports no source while it gives one.
std::wstring target_text(ICoreWebView2ContextMenuTarget* target, int which) {
    LPWSTR s = nullptr;
    switch (which) {
    case 0: target->get_LinkUri(&s); break;
    case 1: target->get_LinkText(&s); break;
    case 2: target->get_SourceUri(&s); break;
    default: target->get_SelectionText(&s); break;
    }
    return take_text(s);
}

// The items of a context menu as a JSON array: the name WebView2 knows an item by, its label and
// shortcut, its command id, whether it is enabled and checked, its kind (COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND)
// and its children.
std::wstring json_items(ICoreWebView2ContextMenuItemCollection* items, int depth) {
    std::wstring out = L"[";
    UINT32 n = 0;
    if (items) items->get_Count(&n);
    bool first = true;
    for (UINT32 i = 0; i < n && i < MENU_ITEMS; i++) {
        ComPtr<ICoreWebView2ContextMenuItem> item;
        if (FAILED(items->GetValueAtIndex(i, &item)) || !item) continue;
        COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND kind = COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND;
        item->get_Kind(&kind);
        LPWSTR s = nullptr;
        item->get_Name(&s);
        std::wstring name = take_text(s);
        s = nullptr;
        item->get_Label(&s);
        std::wstring label = take_text(s);
        s = nullptr;
        item->get_ShortcutKeyDescription(&s);
        std::wstring shortcut = take_text(s);
        INT32 id = 0;
        item->get_CommandId(&id);
        BOOL enabled = FALSE, checked = FALSE;
        item->get_IsEnabled(&enabled);
        item->get_IsChecked(&checked);
        std::wstring children = L"[]";
        if (depth > 0 && kind == COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SUBMENU) {
            ComPtr<ICoreWebView2ContextMenuItemCollection> sub;
            if (SUCCEEDED(item->get_Children(&sub))) children = json_items(sub.Get(), depth - 1);
        }
        if (!first) out += L",";
        first = false;
        out += L"{\"name\":" + json_text(name) + L",\"label\":" + json_text(label) +
               L",\"shortcut\":" + json_text(shortcut) + L",\"id\":" + std::to_wstring(id) +
               L",\"enabled\":" + (enabled ? L"true" : L"false") +
               L",\"checked\":" + (checked ? L"true" : L"false") +
               L",\"kind\":" + std::to_wstring(static_cast<int>(kind)) + L",\"children\":" + children + L"}";
    }
    return out + L"]";
}

// A page asks for a context menu. The request is held until the host answers it (wv_context_menu_answer),
// and the host gets the target, the location (physical pixels from the view's corner), whether the
// keyboard asked (the menu key or Shift+F10) and WebView2's default items as JSON (WV_EVENT_CONTEXT_MENU).
// A request the host cannot hold is left to WebView2, which shows its own menu.
void context_menu_requested(wv_view* v, ICoreWebView2ContextMenuRequestedEventArgs* args) {
    if (v->closing || v->dead) return;
    ComPtr<ICoreWebView2ContextMenuTarget> target;
    if (FAILED(args->get_ContextMenuTarget(&target)) || !target) return;
    COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND kind = COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE;
    target->get_Kind(&kind);
    BOOL editable = FALSE;
    target->get_IsEditable(&editable);
    LPWSTR s = nullptr;
    target->get_PageUri(&s);
    std::wstring page = take_text(s);
    s = nullptr;
    target->get_FrameUri(&s);
    std::wstring frame = take_text(s);
    std::wstring link = target_text(target.Get(), 0), link_text = target_text(target.Get(), 1);
    std::wstring source = target_text(target.Get(), 2), selection = target_text(target.Get(), 3);
    POINT at{0, 0};
    args->get_Location(&at);
    ComPtr<ICoreWebView2ContextMenuItemCollection> items;
    args->get_MenuItems(&items);
    bool keyboard = (GetKeyState(VK_APPS) & 0x8000) || (GetKeyState(VK_F10) & 0x8000);

    std::wstring json = L"{\"kind\":" + std::to_wstring(static_cast<int>(kind)) +
        L",\"x\":" + std::to_wstring(at.x) + L",\"y\":" + std::to_wstring(at.y) +
        L",\"keyboard\":" + (keyboard ? L"true" : L"false") +
        L",\"editable\":" + (editable ? L"true" : L"false") +
        L",\"page\":" + json_text(page) + L",\"frame\":" + json_text(frame) +
        L",\"link\":" + json_maybe(link) + L",\"link_text\":" + json_maybe(link_text) +
        L",\"source\":" + json_maybe(source) + L",\"selection\":" + json_maybe(selection) +
        L",\"items\":" + json_items(items.Get(), MENU_DEPTH) + L"}";

    ComPtr<ICoreWebView2Deferral> deferral;
    if (FAILED(args->GetDeferral(&deferral)) || !deferral) return;
    int32_t id = ++v->last_menu;
    v->menus[id] = HeldMenu{args, deferral};
    if (send_later_text(v, WV_EVENT_CONTEXT_MENU, id, json.c_str())) return;
    v->menus.erase(id);
    deferral->Complete();
}

bool set_response(ICoreWebView2Environment* env, ICoreWebView2WebResourceRequestedEventArgs* args, const ContentReply& reply, IStream* body) {
    ComPtr<ICoreWebView2WebResourceResponse> response;
    HRESULT hr = env->CreateWebResourceResponse(body, reply.status, reply.status == 200 ? L"OK" : L"Not Found", content_headers(reply).c_str(), &response);
    return SUCCEEDED(hr) && response && SUCCEEDED(args->put_Response(response.Get()));
}

// The page with the navigation's token in a meta tag, after its html start tag: the page reads it
// before its own scripts run. Empty when the page has no html start tag.
std::vector<unsigned char> stamp_token(const ContentReply& reply, const std::wstring& token) {
    std::string text(reply.body, reply.body + reply.size);
    size_t at = text.find("<html");
    size_t end = at == std::string::npos ? std::string::npos : text.find('>', at);
    if (end == std::string::npos) return {};
    std::string meta = "<meta name=\"goodnet-token\" content=\"" + std::string(token.begin(), token.end()) + "\">";
    text.insert(end + 1, meta);
    return std::vector<unsigned char>(text.begin(), text.end());
}

// Answers a request for goodnet:// with content_reply, in this callback. The document an
// allowance started is answered for its own request, which carries Sec-Fetch-Site none; any
// other request that cannot be read is refused. An answer is always set: when the page's
// response cannot be made, an empty 404 with the policy header goes out instead, so WebView2's
// own handling never serves the request.
void answer_content(wv_view* v, ICoreWebView2WebResourceRequestedEventArgs* args) {
    ComPtr<ICoreWebView2WebResourceRequest> request;
    LPWSTR uri = nullptr;
    std::wstring url;
    if (SUCCEEDED(args->get_Request(&request)) && request && SUCCEEDED(request->get_Uri(&uri)) && uri) url = uri;
    CoTaskMemFree(uri);
    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_OTHER;
    args->get_ResourceContext(&context);
    // WebView2 does not show a custom scheme's request the Sec-Fetch-Site header, so
    // a request is trusted by where it comes from: the document of the top-level navigation an
    // allowance started, while that navigation is still the one in progress; or a subresource of
    // a view whose committed page is a goodnet page. A web page's request is neither. A frame's
    // document request is never the allowance's: a frame that asks for goodnet withdraws it.
    bool document = context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;
    bool trusted = false;
    if (document) {
        const ContentAsset* opened = content_find(v->internal_open);
        trusted = opened && opened == content_find(url) && v->internal_nav && v->nav_open && v->last_nav == nav_id(v->internal_nav);
        v->internal_open.clear();
        v->internal_nav = 0;
    } else {
        trusted = v->goodnet_committed;
    }
    ContentReply reply = content_reply(url, trusted);
    // The document gets its token here, before any of its scripts runs. A script registered by
    // the navigation's start would race the document's creation, so the token goes in the page.
    std::vector<unsigned char> stamped;
    if (document && trusted && reply.status == 200) {
        v->content_token = make_nonce();
        stamped = stamp_token(reply, v->content_token);
        if (stamped.empty()) {
            v->content_token.clear();
            reply = content_reply(url, false);
        } else {
            // The page's own scripts and styles are requested while it loads, before its
            // navigation completes, so the page is trusted from the moment it is served.
            v->goodnet_committed = true;
            reply.body = stamped.data();
            reply.size = stamped.size();
        }
    }
    if (reply.status == 200) v->content_served++;
    else v->content_refused++;
    // The view's environment is set before the view is handed out, and no navigation runs before
    // that, so a null one is not expected; with none, no response can be made at all.
    ComPtr<ICoreWebView2Environment> env = v->env;
    if (!env) return;
    ComPtr<IStream> body;
    body.Attach(SHCreateMemStream(reply.body, static_cast<UINT>(reply.size)));
    if (body && set_response(env.Get(), args, reply, body.Get())) return;
    // The empty 404 needs no stream. WebResourceRequested has no cancel, so if this fails too,
    // no further answer is possible and the request is left as WebView2 handles it.
    set_response(env.Get(), args, content_reply(url, false), nullptr);
}

// Whether an address is an extension page (chrome-extension:).
bool extension_address(const wchar_t* url) {
    return url && _wcsnicmp(url, L"chrome-extension:", 17) == 0;
}

// Whether an address starts with a popup's extension root, ignoring case.
bool under_prefix(const std::wstring& prefix, const wchar_t* url) {
    return url && _wcsnicmp(url, prefix.c_str(), prefix.size()) == 0;
}

HRESULT add_handlers(wv_view* v) {
    HRESULT hr = v->web->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2SourceChangedEventArgs* args) -> HRESULT {
                BOOL fresh = TRUE;
                if (args) args->get_IsNewDocument(&fresh);
                if (fresh) {
                    kill_timer(v->source_timer);
                    v->source_timer = 0;
                } else if (v->source_long && !v->closing) {
                    // The page's last address was a long one: a page that changes such an address all
                    // the time would keep the window busy with reading it, so the next is read later.
                    if (!v->source_timer) {
                        std::shared_ptr<bool> alive = v->alive;
                        v->source_timer = set_timer(LONG_SOURCE_MS, [v, alive] {
                            if (!*alive || v->closing) return;
                            v->source_timer = 0;
                            tell_source(v, 1);
                        });
                    }
                    return S_OK;
                }
                tell_source(v, fresh ? 0 : 1);
                return S_OK;
            }).Get(),
        &v->source);
    if (FAILED(hr)) return hr;
    hr = v->web->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [v](ICoreWebView2*, IUnknown*) -> HRESULT {
                // A title that follows another closely is read later, once for all that come meanwhile.
                if (v->title_timer) return S_OK;
                ULONGLONG gone = GetTickCount64() - v->title_at;
                if (gone < TITLE_MS && !v->closing) {
                    std::shared_ptr<bool> alive = v->alive;
                    v->title_timer = set_timer(static_cast<UINT>(TITLE_MS - gone), [v, alive] {
                        if (!*alive || v->closing) return;
                        v->title_timer = 0;
                        tell_title(v);
                    });
                    if (v->title_timer) return S_OK;
                }
                tell_title(v);
                return S_OK;
            }).Get(),
        &v->title);
    if (FAILED(hr)) return hr;
    hr = v->web->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                UINT64 id = 0;
                args->get_NavigationId(&id);
                // Any navigation uses up the allowance and the trust of the page it leaves, so
                // both are taken before anything below can refuse the navigation.
                bool from_goodnet = v->goodnet_committed;
                v->goodnet_committed = false;
                v->content_token.clear();
                std::wstring allowed;
                allowed.swap(v->internal_allow);
                v->internal_open.clear();
                v->internal_nav = 0;
                std::wstring extension_allowed;
                extension_allowed.swap(v->extension_allow);
                // An agent's page: what its rules refuse never starts. The host is told, and
                // hears no more of a navigation it never heard of (a redirect it did).
                if (v->agent_filter) {
                    LPWSTR uri = nullptr;
                    bool ok = SUCCEEDED(args->get_Uri(&uri)) && uri && agent_url_ok(uri, v->agent_local, false);
                    if (!ok && SUCCEEDED(args->put_Cancel(TRUE))) {
                        if (nav_id(id) != v->last_nav) v->refused_nav = id;
                        send_later_text(v, WV_EVENT_NAV_REFUSED, nav_id(id), uri ? uri : L"");
                        CoTaskMemFree(uri);
                        return S_OK;
                    }
                    v->agent_nav = nav_address(uri ? uri : L"");
                    v->agent_nav_at = GetTickCount64();
                    CoTaskMemFree(uri);
                }
                // An extension page starts only as the one address the host allowed.
                LPWSTR ext_target = nullptr;
                bool ext_refused = SUCCEEDED(args->get_Uri(&ext_target)) && extension_address(ext_target) &&
                                   (extension_allowed.empty() || extension_allowed != ext_target);
                CoTaskMemFree(ext_target);
                if (ext_refused) {
                    args->put_Cancel(TRUE);
                    if (nav_id(id) != v->last_nav) v->refused_nav = id;
                    return S_OK;
                }
                // An extension popup stays on its own extension's pages: any other address it starts is
                // cancelled and reported.
                if (!v->popup_prefix.empty()) {
                    LPWSTR popup_uri = nullptr;
                    bool popup_ok = SUCCEEDED(args->get_Uri(&popup_uri)) && under_prefix(v->popup_prefix, popup_uri);
                    if (!popup_ok) {
                        args->put_Cancel(TRUE);
                        if (nav_id(id) != v->last_nav) v->refused_nav = id;
                        send_later_text(v, WV_EVENT_NAV_REFUSED, nav_id(id), popup_uri ? popup_uri : L"");
                        CoTaskMemFree(popup_uri);
                        return S_OK;
                    }
                    CoTaskMemFree(popup_uri);
                }
                // A page does not open another browser's pages or an about: address other than
                // about:blank; the navigation is cancelled as a refused one, with no NAV_START.
                LPWSTR browser_uri = nullptr;
                bool browser_refused = SUCCEEDED(args->get_Uri(&browser_uri)) && browser_uri && browser_address(browser_uri);
                CoTaskMemFree(browser_uri);
                if (browser_refused) {
                    args->put_Cancel(TRUE);
                    if (nav_id(id) != v->last_nav) v->refused_nav = id;
                    return S_OK;
                }
                // A goodnet:// address starts only from a goodnet page or as the one address the
                // host allowed, never as a redirect.
                // The allowance names a table page: the address must be the one the host allowed, a
                // trailing slash aside (WebView2 may add one). The settings page is one page for every
                // section, so another section is a different address. An address that names no page
                // is the same only as itself, and is answered 404.
                LPWSTR target = nullptr;
                if (SUCCEEDED(args->get_Uri(&target)) && target && content_is_goodnet(target)) {
                    BOOL redirected = FALSE;
                    args->get_IsRedirected(&redirected);
                    const ContentAsset* asked = content_find(allowed);
                    bool same = !allowed.empty() && (asked ? asked == content_find(target) && content_same_address(allowed, target) : allowed == target);
                    bool ok = !redirected && (from_goodnet || same);
                    if (ok) {
                        v->internal_open = target;
                        v->internal_nav = id;
                    }
                    if (!ok) {
                        args->put_Cancel(TRUE);
                        if (nav_id(id) != v->last_nav) v->refused_nav = id;
                        CoTaskMemFree(target);
                        return S_OK;
                    }
                }
                CoTaskMemFree(target);
                LPWSTR store = nullptr;
                if (SUCCEEDED(args->get_Uri(&store)) && store_address(store)) store_watch(v);
                CoTaskMemFree(store);
                // The probe is only asked about: nothing stopped the page from leaving,
                // and it stays as it is.
                if (v->probing) {
                    LPWSTR uri = nullptr;
                    bool blank = SUCCEEDED(args->get_Uri(&uri)) && uri && wcscmp(uri, L"about:blank") == 0;
                    CoTaskMemFree(uri);
                    if (blank && SUCCEEDED(args->put_Cancel(TRUE))) {
                        cancel_dialogs(v);
                        v->probing = false;
                        v->probe_nav = id;
                        send_later(v, WV_EVENT_LEAVE, 1);
                        return S_OK;
                    }
                }
                v->last_nav = nav_id(id);
                v->nav_url.clear();
                LPWSTR to = nullptr;
                if (SUCCEEDED(args->get_Uri(&to)) && to) v->nav_url = nav_address(to);
                CoTaskMemFree(to);
                cancel_dialogs(v);
                cancel_permissions(v);
                cancel_menus(v);
                block_windows(v);
                v->nav_open = true;
                v->kept = false;
                v->key_pending = false;
                v->volume_late = false;
                if (v->volume_next != 100) {
                    // Another site has a volume of its own, which the host says as soon as it hears of this: until then none.
                    LPWSTR here = nullptr;
                    v->web->get_Source(&here);
                    if (here && origin_part(here) != origin_part(v->nav_url)) {
                        v->volume_next = 100;
                        volume_sync(v);
                    }
                    CoTaskMemFree(here);
                }
                hide_aim(v, v->nav_url);
                send_later_text(v, WV_EVENT_NAV_START, v->last_nav, nav_kind_text(args).c_str());
                return S_OK;
            }).Get(),
        &v->nav_start);
    if (FAILED(hr)) return hr;
    hr = v->web->add_FrameNavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                // A frame does not open another browser's pages or an about: address either.
                LPWSTR browser_uri = nullptr;
                bool browser_refused = SUCCEEDED(args->get_Uri(&browser_uri)) && browser_uri && browser_address(browser_uri);
                CoTaskMemFree(browser_uri);
                if (browser_refused) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }
                // A goodnet page has no frames (its policy says so), so no frame shows one.
                LPWSTR ext = nullptr;
                bool extension = SUCCEEDED(args->get_Uri(&ext)) && extension_address(ext);
                CoTaskMemFree(ext);
                if (extension) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }
                LPWSTR target = nullptr;
                bool internal = SUCCEEDED(args->get_Uri(&target)) && target && content_is_goodnet(target);
                CoTaskMemFree(target);
                if (internal) {
                    // A frame that asks for a goodnet page withdraws the allowance: no frame's
                    // document is the one a top-level navigation was allowed.
                    v->internal_open.clear();
                    v->internal_nav = 0;
                    args->put_Cancel(TRUE);
                    return S_OK;
                }
                // A popup's frame stays under its extension's root too.
                if (!v->popup_prefix.empty()) {
                    LPWSTR popup_uri = nullptr;
                    bool popup_ok = SUCCEEDED(args->get_Uri(&popup_uri)) && under_prefix(v->popup_prefix, popup_uri);
                    if (!popup_ok && SUCCEEDED(args->put_Cancel(TRUE))) send_later_text(v, WV_EVENT_NAV_REFUSED, 0, popup_uri ? popup_uri : L"");
                    CoTaskMemFree(popup_uri);
                    return S_OK;
                }
                if (!v->agent_filter) return S_OK;
                LPWSTR uri = nullptr;
                bool ok = SUCCEEDED(args->get_Uri(&uri)) && uri && agent_url_ok(uri, v->agent_local, true);
                if (!ok && SUCCEEDED(args->put_Cancel(TRUE))) send_later_text(v, WV_EVENT_NAV_REFUSED, 0, uri ? uri : L"");
                CoTaskMemFree(uri);
                return S_OK;
            }).Get(),
        &v->frame_nav_start);
    if (FAILED(hr)) return hr;
    v->has_frame_nav_start = true;
    // An agent's page gets no permission it asks for: nobody is there to be asked, and a page
    // must not be able to reach the camera, the microphone, the position, notifications or
    // the clipboard through a request. The answer is set here, at once, as the rule is fixed.
    hr = v->web->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                FrameHook* frame = v->asking_frame;
                v->asking_frame = nullptr;
                if (v->agent_filter) {
                    args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                    return S_OK;
                }
                // A second download the page starts needs a say. One that follows a click in the
                // page (a page that saves many files does it over time, so the engine's own word,
                // IsUserInitiated, may say no) is let through for the click's sake only, never kept
                // in the profile; those past the first few of a click wait for a say (more_downloads).
                // For any other the user is asked, once a page: the answer counts as long as the
                // page is there, and until it comes nothing more is saved.
                COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
                BOOL user = FALSE;
                bool known = SUCCEEDED(args->get_PermissionKind(&kind));
                if (known && kind != COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS) {
                    hold_permission(v, args, kind, frame);
                    return S_OK;
                }
                if (known && kind == COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS) {
                    ComPtr<ICoreWebView2PermissionRequestedEventArgs3> args3;
                    if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3)))) args3->put_SavesInProfile(FALSE);
                    if (FAILED(args->get_IsUserInitiated(&user))) user = FALSE;
                    ULONGLONG click = page_click(v);
                    if (click && GetTickCount64() - click <= USER_DOWNLOAD_MS) user = TRUE;
                    if (v->auto_say == wv_view::AutoSay::Yes || (user && v->auto_say == wv_view::AutoSay::None)) {
                        args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
                    } else if (v->auto_say == wv_view::AutoSay::None) {
                        v->auto_say = wv_view::AutoSay::Asked;
                        hold_permission(v, args, kind, frame);
                    } else {
                        args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                    }
                }
                return S_OK;
            }).Get(),
        &v->permission);
    if (FAILED(hr)) return hr;
    v->has_permission = true;
    hr = v->web->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [v](ICoreWebView2* web, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                BOOL ok = FALSE;
                UINT64 id = 0;
                args->get_NavigationId(&id);
                if (v->probe_nav && id == v->probe_nav) {
                    v->probe_nav = 0;
                    return S_OK;
                }
                if (v->refused_nav && id == v->refused_nav) {
                    v->refused_nav = 0;
                    return S_OK;
                }
                // An earlier navigation that ends late (a page still loading when the next one starts)
                // does not end the one in progress, nor trust its page.
                bool current = nav_id(id) == v->last_nav;
                if (current) v->nav_open = false;
                args->get_IsSuccess(&ok);
                // What its address stands for was refused: told like one refused by its text.
                if (!ok && current && v->net && agent_net_refused(net_of(v), net_target(v->agent_nav), v->agent_nav_at - (std::min)(v->agent_nav_at, AGENT_EARLY_MS))) {
                    send_later_text(v, WV_EVENT_NAV_REFUSED, v->last_nav, v->agent_nav.c_str());
                }
                LPWSTR s = nullptr;
                HRESULT hr = web->get_Source(&s);
                if (ok && current && SUCCEEDED(hr) && s && content_is_goodnet(s)) v->goodnet_committed = true;
                if (v->store_on && v->store_world.empty() && SUCCEEDED(hr) && store_address(s)) store_connect(v);
                int status = 0;
                ComPtr<ICoreWebView2NavigationCompletedEventArgs2> args2;
                if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2)))) args2->get_HttpStatusCode(&status);
                COREWEBVIEW2_WEB_ERROR_STATUS error = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                if (!ok && !status && SUCCEEDED(args->get_WebErrorStatus(&error))) status = -static_cast<int>(error);
                std::wstring text = std::to_wstring(status) + L" " + (SUCCEEDED(hr) && s ? s : L"");
                send_later_text(v, WV_EVENT_NAV_DONE, (ok ? 1 : 0) | (nav_id(id) << 1), text.c_str());
                CoTaskMemFree(s);
                return S_OK;
            }).Get(),
        &v->nav_done);
    if (FAILED(hr)) return hr;
    hr = v->web->add_ContentLoading(
        Callback<ICoreWebView2ContentLoadingEventHandler>(
            [v](ICoreWebView2* web, ICoreWebView2ContentLoadingEventArgs* args) -> HRESULT {
                UINT64 id = 0;
                args->get_NavigationId(&id);
                LPWSTR s = nullptr;
                HRESULT hr = web->get_Source(&s);
                // A request still held belongs to the page that is gone: answered after
                // this commit it could end the browser process.
                block_windows(v);
                orphan_dialogs(v);
                cancel_permissions(v);
                v->auto_say = wv_view::AutoSay::None;
                bool title_waits = v->title_timer != 0;
                kill_timer(v->title_timer);
                v->title_timer = 0;
                v->committed_at = GetTickCount64();
                v->nav_open = false;
                v->nav_url.clear();
                v->busy_bits = 0;
                v->live_top = 0;
                v->volume_here = v->volume_script_for != 100 || v->volume_late;
                v->volume_late = false;
                v->volume_doc++;
                v->volume_turn++;
                v->volume_looks = 0;
                v->volume_looking = v->volume_looked = v->volume_lost = false;
                v->volume_strange = 0;
                v->volume_stranger = 0;
                for (auto& h : v->frames) h->live = 0;
                v->top_told = v->top_guess = v->top_video = false;
                v->top_turn++;
                v->top_w = v->top_h = 0;
                v->top_sent = wv_view::NO_COLOUR;
                kill_timer(v->top_timer);
                v->top_timer = 0;
                if (v->paper) {
                    v->paper = false;
                    put_base(v);
                }
                pip_reset(v);
                if (v->store_wanted && SUCCEEDED(hr) && store_address(s)) {
                    store_watch(v);
                    store_connect(v);
                } else if (v->store_on || v->store_doc) {
                    store_leave(v);
                }
                hide_commit(v, SUCCEEDED(hr) && s ? s : L"");
                BOOL error = FALSE;
                args->get_IsErrorPage(&error);
                send_later_text(v, WV_EVENT_COMMIT, error ? -nav_id(id) : nav_id(id), SUCCEEDED(hr) ? s : nullptr);
                // The new document's first title is told at once, after its commit.
                if (title_waits) tell_title(v);
                v->title_at = 0;
                // The host forgets what the old document showed at its commit; the
                // downloads go on.
                if (v->downloads > 0) send_busy(v);
                CoTaskMemFree(s);
                return S_OK;
            }).Get(),
        &v->content);
    if (FAILED(hr)) return hr;
    // The download a navigation became comes from the address it asked for last, usually after
    // its NavigationCompleted (a failure): the host hears of it as an end with success at the
    // page's current URL, as nothing was committed. Any other download (a link's, a frame's)
    // leaves the navigation that is open alone: its page is still on its way out. One that
    // comes from that address while the navigation is still open may be either, so the
    // navigation is stopped: ended in any case, and not only said to be. The download itself
    // goes on as WebView2 does it.
    ComPtr<ICoreWebView2_4> web4;
    if (SUCCEEDED(v->web.As(&web4))) {
        hr = web4->add_DownloadStarting(
            Callback<ICoreWebView2DownloadStartingEventHandler>(
                [v](ICoreWebView2* web, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                    bool navigation = !v->nav_url.empty() && nav_address(download_address(args)) == v->nav_url;
                    if (navigation) {
                        v->nav_url.clear();
                        if (v->nav_open) web->Stop();
                        v->nav_open = false;
                        LPWSTR s = nullptr;
                        HRESULT hr = web->get_Source(&s);
                        std::wstring text = L"0 ";
                        if (SUCCEEDED(hr) && s) text += s;
                        send_later_text(v, WV_EVENT_NAV_DONE, 1 | (v->last_nav << 1), text.c_str());
                        CoTaskMemFree(s);
                    }
                    if (!v->agent_filter) {
                        LPWSTR page = nullptr;
                        web->get_Source(&page);
                        std::wstring id = page ? store_package(page, download_address(args)) : std::wstring();
                        CoTaskMemFree(page);
                        if (!id.empty()) {
                            args->put_Handled(TRUE);
                            args->put_Cancel(TRUE);
                            // A page can start this download by itself; its button is one the user pressed.
                            if (page_click(v) && GetTickCount64() - page_click(v) <= USER_DOWNLOAD_MS) send_later_text(v, WV_EVENT_STORE_ADD, 0, id.c_str());
                            return S_OK;
                        }
                    }
                    if (more_downloads(v, web, args)) return S_OK;
                    download_started(v, web, args);
                    return S_OK;
                }).Get(),
            &v->download);
        if (FAILED(hr)) return hr;
    }
    // The browser's own download window is kept shut; a download from a popup that closed
    // itself opens it on the opener all the same.
    ComPtr<ICoreWebView2_9> web9;
    if (SUCCEEDED(v->web.As(&web9))) {
        hr = web9->add_IsDefaultDownloadDialogOpenChanged(
            Callback<ICoreWebView2IsDefaultDownloadDialogOpenChangedEventHandler>(
                [](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                    ComPtr<ICoreWebView2_9> sender9;
                    BOOL open = FALSE;
                    if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&sender9))) && SUCCEEDED(sender9->get_IsDefaultDownloadDialogOpen(&open)) &&
                        open && !dl_window_wanted()) {
                        sender9->CloseDefaultDownloadDialog();
                    }
                    return S_OK;
                }).Get(),
            &v->dl_dialog);
        v->has_dl_dialog = SUCCEEDED(hr);
    }
    // A certificate error is only reported: the action is left alone, so WebView2 does
    // what it does without a handler (its error page for a navigation).
    ComPtr<ICoreWebView2_14> web14;
    if (SUCCEEDED(v->web.As(&web14))) {
        hr = web14->add_ServerCertificateErrorDetected(
            Callback<ICoreWebView2ServerCertificateErrorDetectedEventHandler>(
                [v](ICoreWebView2*, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args) -> HRESULT {
                    LPWSTR s = nullptr;
                    HRESULT hr = args->get_RequestUri(&s);
                    send_later_text(v, WV_EVENT_CERT_ERROR, 0, SUCCEEDED(hr) ? s : nullptr);
                    CoTaskMemFree(s);
                    return S_OK;
                }).Get(),
            &v->cert_error);
        if (FAILED(hr)) return hr;
    }
    hr = v->web->add_HistoryChanged(
        Callback<ICoreWebView2HistoryChangedEventHandler>(
            [v](ICoreWebView2* web, IUnknown*) -> HRESULT {
                BOOL back = FALSE, forward = FALSE;
                web->get_CanGoBack(&back);
                web->get_CanGoForward(&forward);
                send_later(v, WV_EVENT_HISTORY, (back ? 1 : 0) | (forward ? 2 : 0));
                return S_OK;
            }).Get(),
        &v->history);
    if (FAILED(hr)) return hr;
    hr = v->web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                if (v->closing || content_window_refused(v, args)) {
                    args->put_Handled(TRUE);
                } else if (gesture_held(v)) {
                    OutputDebugStringA("wvshim: a new window asked for within goodnet's gesture hold was refused\n");
                    args->put_Handled(TRUE);
                } else {
                    window_requested(v, args);
                }
                return S_OK;
            }).Get(),
        &v->new_window);
    if (FAILED(hr)) return hr;
    // The page's context menu is held for the host (context_menu_requested); a view without a host
    // answer keeps WebView2's own menu.
    ComPtr<ICoreWebView2_11> web11;
    if (SUCCEEDED(v->web.As(&web11))) {
        hr = web11->add_ContextMenuRequested(
            Callback<ICoreWebView2ContextMenuRequestedEventHandler>(
                [v](ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* args) -> HRESULT {
                    context_menu_requested(v, args);
                    return S_OK;
                }).Get(),
            &v->context_menu);
        if (FAILED(hr)) return hr;
        v->has_context_menu = true;
    }
    hr = v->web->add_ContainsFullScreenElementChanged(
        Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
            [v](ICoreWebView2* web, IUnknown*) -> HRESULT {
                BOOL full = FALSE;
                if (SUCCEEDED(web->get_ContainsFullScreenElement(&full)) && full && gesture_held(v)) {
                    // goodnet does not resize its window for it. WebView2 has no call that leaves
                    // fullscreen, so the page's document is asked to leave it (see leave_fullscreen).
                    OutputDebugStringA("wvshim: fullscreen asked for within goodnet's gesture hold was left\n");
                    std::shared_ptr<bool> alive = v->alive;
                    post([v, alive] {
                        if (*alive && !v->closing) leave_fullscreen(v);
                    });
                    return S_OK;
                }
                send_later(v, WV_EVENT_FULL_SCREEN, full ? 1 : 0);
                v->top_turn++;
                v->top_doubt = wv_view::NO_COLOUR;
                v->top_rest = GetTickCount64() + TOP_REST_MS;
                if (!full) look_top(v, TOP_LOOK_MS, true);
                return S_OK;
            }).Get(),
        &v->full_screen);
    if (FAILED(hr)) return hr;
    hr = v->web->add_WindowCloseRequested(
        Callback<ICoreWebView2WindowCloseRequestedEventHandler>(
            [v](ICoreWebView2*, IUnknown*) -> HRESULT {
                send_later(v, WV_EVENT_CLOSE_REQUESTED, 0);
                return S_OK;
            }).Get(),
        &v->close_requested);
    if (FAILED(hr)) return hr;
    // The click, device and key reports; nothing else of the page's messages is used.
    hr = v->web->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                content_reported(v, args, true);
                LPWSTR s = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&s)) && s) {
                    click_reported(v, s);
                    busy_reported(v, s, nullptr);
                    names_reported(v, s, nullptr, args);
                    paper_reported(v, s);
                    watch_reported(v, s);
                    top_reported(v, s, nullptr);
                    key_reported(v, s);
                }
                CoTaskMemFree(s);
                return S_OK;
            }).Get(),
        &v->message);
    if (FAILED(hr)) return hr;
    // The goodnet:// scheme: every request to it is answered here, from the table (answer_content).
    hr = v->web->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                answer_content(v, args);
                return S_OK;
            }).Get(),
        &v->content_request);
    if (FAILED(hr)) return hr;
    // The filter is a glob over the normalized URI (the scheme is lower case there), so goodnet:*
    // reaches every goodnet address, goodnet:settings and goodnet:/x included.
    hr = v->web->AddWebResourceRequestedFilter(L"goodnet:*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    if (FAILED(hr)) return hr;
    hr = v->web->add_ScriptDialogOpening(
        Callback<ICoreWebView2ScriptDialogOpeningEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2ScriptDialogOpeningEventArgs* args) -> HRESULT {
                dialog_opening(v, args);
                return S_OK;
            }).Get(),
        &v->script_dialog);
    if (FAILED(hr)) return hr;
    hr = v->web->add_ProcessFailed(
        Callback<ICoreWebView2ProcessFailedEventHandler>(
            [v](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                process_failed(v, args);
                return S_OK;
            }).Get(),
        &v->failed);
    if (FAILED(hr)) return hr;
    // The icon changing is only reported; the host asks for the image when it wants it.
    ComPtr<ICoreWebView2_15> web15;
    if (SUCCEEDED(v->web.As(&web15))) {
        hr = web15->add_FaviconChanged(
            Callback<ICoreWebView2FaviconChangedEventHandler>(
                [v](ICoreWebView2*, IUnknown*) -> HRESULT {
                    send_later(v, WV_EVENT_FAVICON, 0);
                    return S_OK;
                }).Get(),
            &v->favicon);
        if (FAILED(hr)) return hr;
        v->has_favicon = true;
    }
    // The page starting or stopping sound is only reported.
    ComPtr<ICoreWebView2_8> web8;
    if (SUCCEEDED(v->web.As(&web8))) {
        hr = web8->add_IsDocumentPlayingAudioChanged(
            Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
                [v](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                    BOOL playing = FALSE;
                    ComPtr<ICoreWebView2_8> now;
                    if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&now)))) now->get_IsDocumentPlayingAudio(&playing);
                    send_later(v, WV_EVENT_AUDIO, playing ? 1 : 0);
                    return S_OK;
                }).Get(),
            &v->audio);
        if (FAILED(hr)) return hr;
        v->has_audio = true;
    }
    // Frames are watched for what they hold when they navigate or end (frame_navigating).
    ComPtr<ICoreWebView2_4> frames4;
    if (SUCCEEDED(v->web.As(&frames4))) {
        hr = frames4->add_FrameCreated(
            Callback<ICoreWebView2FrameCreatedEventHandler>(
                [v](ICoreWebView2*, ICoreWebView2FrameCreatedEventArgs* args) -> HRESULT {
                    ComPtr<ICoreWebView2Frame> frame;
                    if (!v->closing && SUCCEEDED(args->get_Frame(&frame)) && frame) hook_frame(v, frame.Get());
                    return S_OK;
                }).Get(),
            &v->frame_created);
        if (FAILED(hr)) return hr;
        v->has_frame_created = true;
    }
    v->nonce = make_nonce();
    std::wstring ear = make_nonce();
    if (v->nonce.empty() || ear.empty()) return E_FAIL;
    v->ear = L"_" + ear;
    hr = v->web->AddScriptToExecuteOnDocumentCreated(click_script(v->nonce).c_str(), nullptr);
    if (FAILED(hr)) return hr;
    hr = v->web->AddScriptToExecuteOnDocumentCreated(busy_script(v->nonce, v->ear, v->names).c_str(), nullptr);
    if (FAILED(hr)) return hr;
    hr = v->web->AddScriptToExecuteOnDocumentCreated(paper_script(v->nonce).c_str(), nullptr);
    if (FAILED(hr)) return hr;
    v->key_nonce = make_nonce();
    if (v->key_nonce.empty()) return E_FAIL;
    if (v->top_ok && top_wanted) add_top(v);
    if (v->watch_on) add_watch(v);
    hr = add_key_script(v);
    if (FAILED(hr)) return hr;
    return add_controller_handlers(v);
}

HRESULT make_view(ICoreWebView2Controller* controller, wv_event_fn events, void* events_user, wv_view** out, bool top_ok = false, bool watched = false, bool names = false) {
    auto v = std::make_unique<wv_view>();
    v->names = names;
    v->controller = controller;
    v->top_ok = top_ok;
    v->watch_on = watched && !watch_text.empty();
    v->origin = std::make_shared<Origin>();
    v->origin->controller = controller;
    v->events = events;
    v->events_user = events_user;
    HRESULT hr = controller->get_CoreWebView2(&v->web);
#ifdef WVSHIM_TEST
    keep_off_displays(engine_pid(v.get()));
#endif
    // The browser's own dialogs are off: ScriptDialogOpening is raised only then, and the
    // host draws them.
    if (SUCCEEDED(hr)) {
        ComPtr<ICoreWebView2Settings> settings;
        hr = v->web->get_Settings(&settings);
        if (SUCCEEDED(hr)) hr = settings->put_AreDefaultScriptDialogsEnabled(FALSE);
    }
    if (SUCCEEDED(hr)) hr = add_handlers(v.get());
    if (FAILED(hr)) {
        if (v->web) remove_handlers(v.get());
        controller->Close();
        return hr;
    }
    all_views.push_back(v.get());
    *out = v.release();
    return S_OK;
}

// Each creation reports once: by its posted completion, or by the failure its
// call returns, whichever comes first.
struct Once {
    bool done = false;
};

HRESULT started(HRESULT hr, Once& once) {
    if (SUCCEEDED(hr)) return hr;
    if (once.done) return S_OK;
    once.done = true;
    return hr;
}

bool usable(wv_view* v) { return v && !v->closing && !v->dead; }

// The page frame's window: extra slot 0 holds the background colour, slot 1 the size and
// radius its region was built for (0 when it has none).
const wchar_t FRAME_CLASS[] = L"GoodnetPageFrame";

// What the host draws over a page frame, kept out of its region (wv_frame_cut).
struct FrameCut {
    int32_t left = 0, top = 0, x = 0, y = 0, w = 0, h = 0, radius = 0;
    bool any() const { return left > 0 || top > 0 || (w > 0 && h > 0); }
};
std::map<HWND, FrameCut> frame_cuts;

LRESULT CALLBACK frame_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCDESTROY) frame_cuts.erase(h);
    if (msg == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(h, &r);
        COLORREF c = static_cast<COLORREF>(GetWindowLongPtrW(h, 0));
        HBRUSH b = CreateSolidBrush(c);
        FillRect(reinterpret_cast<HDC>(wp), &r, b);
        DeleteObject(b);
        return 1;
    }
    // The engine hid the page that had the keyboard, and Windows gave it to what is behind the page, where every key would
    // end. The window itself decides who has it next.
    if (msg == WM_SETFOCUS && GetActiveWindow() == GetAncestor(h, GA_ROOT)) {
        SetFocus(GetParent(h));
        return 0;
    }
    if (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) return SendMessageW(GetParent(h), msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

COLORREF colorref(uint32_t rgb) { return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }

// A region of w x h whose corners hold exactly the pixels whose centres are inside the
// circle of radius r: one rectangle per corner row and one for the middle. square: WV_SQUARE_*.
HRGN round_region(int w, int h, int r, int square = 0) {
    std::vector<RECT> rows;
    rows.reserve(2 * r + 1);
    auto corner_row = [&](int y, int edge) {
        double dy = r - (edge + 0.5);
        int inset = static_cast<int>(std::ceil(r - 0.5 - std::sqrt(static_cast<double>(r) * r - dy * dy)));
        bool top = y < r;
        rows.push_back(RECT{top && square & WV_SQUARE_LEFT ? 0 : inset, y, top && square & WV_SQUARE_RIGHT ? w : w - inset, y + 1});
    };
    for (int y = 0; y < r; y++) corner_row(y, y);
    if (h > 2 * r) rows.push_back(RECT{0, r, w, h - r});
    for (int y = h - r; y < h; y++) corner_row(y, h - 1 - y);
    std::vector<char> buf(sizeof(RGNDATAHEADER) + rows.size() * sizeof(RECT));
    RGNDATA* d = reinterpret_cast<RGNDATA*>(buf.data());
    d->rdh = {sizeof(RGNDATAHEADER), RDH_RECTANGLES, static_cast<DWORD>(rows.size()),
              static_cast<DWORD>(rows.size() * sizeof(RECT)), {0, 0, w, h}};
    memcpy(d->Buffer, rows.data(), rows.size() * sizeof(RECT));
    return ExtCreateRegion(nullptr, static_cast<DWORD>(buf.size()), d);
}

// Gives a frame of w x h the region of its corners and its cut; none when it is a plain rectangle.
bool shape_frame(HWND f, int w, int h, int radius) {
    auto it = frame_cuts.find(f);
    bool cut = it != frame_cuts.end() && it->second.any();
    int square = radius & (WV_SQUARE_LEFT | WV_SQUARE_RIGHT);
    radius &= 0xFFF;
    if (w == 0 || h == 0 || (radius == 0 && !cut)) {
        SetWindowRgn(f, nullptr, TRUE);
        return true;
    }
    HRGN rg = radius > 0 ? round_region(w, h, radius, square) : CreateRectRgn(0, 0, w, h);
    if (!rg) return false;
    if (cut) {
        const FrameCut& c = it->second;
        auto take = [&](HRGN part) {
            if (!part) return;
            CombineRgn(rg, rg, part, RGN_DIFF);
            DeleteObject(part);
        };
        if (c.top > 0) take(CreateRectRgn(0, 0, w, c.top));
        if (c.left > 0) take(CreateRectRgn(0, 0, c.left, h));
        if (c.w > 0 && c.h > 0) {
            HRGN hole = c.radius > 0 ? round_region(c.w, c.h, (std::min)(c.radius, (std::min)(c.w, c.h) / 2)) : CreateRectRgn(0, 0, c.w, c.h);
            if (hole) OffsetRgn(hole, c.x, c.y);
            take(hole);
        }
    }
    if (SetWindowRgn(f, rg, TRUE)) return true;
    DeleteObject(rg);
    return false;
}

// The window a hidden view sits in; it is never shown.
const wchar_t HOLD_CLASS[] = L"GoodnetProfileHolder";

LRESULT CALLBACK hold_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    return DefWindowProcW(h, msg, wp, lp);
}

HWND make_hold_window() {
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(&__ImageBase);
    WNDCLASSEXW k{};
    k.cbSize = sizeof k;
    k.lpfnWndProc = hold_proc;
    k.hInstance = inst;
    k.lpszClassName = HOLD_CLASS;
    if (!RegisterClassExW(&k) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, HOLD_CLASS, L"", WS_POPUP, -32000, -32000, 1, 1, nullptr, nullptr, inst, nullptr);
}

// Keeps the profile of a view that is not private, if none is kept yet; from: that view, null for the hidden one.
void keep_profile(ProfileHold& hold, ICoreWebView2* web, wv_view* from) {
    if (hold.profile || !web) return;
    ComPtr<ICoreWebView2> keep(web);
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    if (SUCCEEDED(keep.As(&web13)) && SUCCEEDED(web13->get_Profile(&profile))) {
        hold.profile = profile;
        hold.from = from;
    }
}

// The view is about to go, and the profile that came from it with it.
void forget_profile(wv_view* view) {
    auto hold = view->hold;
    if (!hold || hold->from != view) return;
    hold->from = nullptr;
    hold->profile.Reset();
}

// Whether there is a profile that works: the one kept, or that of a view which is there still.
bool have_profile(const std::shared_ptr<ProfileHold>& hold) {
    for (wv_view* o : all_views) {
        if (hold->profile) break;
        if (o->hold == hold && !o->dead && !o->closing) keep_profile(*hold, o->web.Get(), o);
    }
    return hold->profile != nullptr;
}

void drop_hidden(ProfileHold& hold) {
    hold.for_stay = false;
    hold.profile.Reset();
    hold.from = nullptr;
    if (hold.controller) {
        hold.controller->Close();
        hold.controller.Reset();
    }
    if (hold.parent) {
        DestroyWindow(hold.parent);
        hold.parent = nullptr;
    }
}

void drop_hold(ProfileHold& hold) {
    hold.stays = false;
    auto waiting = std::move(hold.waiting);
    hold.waiting.clear();
    for (auto& w : waiting) w(false);
    drop_hidden(hold);
    hold.env.Reset();
}


// The hidden view only fetches what a retry asks for: no script runs in it, no window it asks
// for opens, nothing it asks permission for is given and no dialog is answered.
void lock_retry_view(ICoreWebView2* web) {
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(web->get_Settings(&settings))) {
        settings->put_IsScriptEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
    }
    EventRegistrationToken token{};
    web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                args->put_Handled(TRUE);
                return S_OK;
            }).Get(),
        &token);
    web->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                return S_OK;
            }).Get(),
        &token);
    // With the browser's own dialogs off a dialog is only raised here, and left unanswered it is
    // refused.
    web->add_ScriptDialogOpening(
        Callback<ICoreWebView2ScriptDialogOpeningEventHandler>(
            [](ICoreWebView2*, ICoreWebView2ScriptDialogOpeningEventArgs*) -> HRESULT { return S_OK; }).Get(),
        &token);
}

void make_hidden(const std::shared_ptr<ProfileHold>& hold);

// Whether the environment has a view, but for this one.
bool has_view(const std::shared_ptr<ProfileHold>& hold, wv_view* but) {
    return std::any_of(all_views.begin(), all_views.end(), [&](wv_view* o) { return o != but && o->hold == hold && !o->dead; });
}

// The last view of an environment whose browser is to go on is about to close: a hidden one is made in its place.
void stay_on(wv_view* view) {
    auto hold = view->hold;
    if (!hold || !hold->stays || hold->controller || hold->making || has_view(hold, view)) return;
    hold->env = view->env;
    hold->for_stay = true;
    make_hidden(hold);
}

// Closes a view. While the hidden view that is to keep its browser going is being made, that comes first: a
// profile forgets its sign-ins as soon as no view is in it. Its own window may go before that.
void close_view(wv_view* view) {
    auto hold = view->hold;
    if (!hold || !hold->making) {
        view->controller->Close();
        return;
    }
    view->controller->put_IsVisible(FALSE);
    view->controller->put_ParentWindow(hold->parent);
    hold->waiting.push_back([c = view->controller](bool) { c->Close(); });
}

// Whether the engine saves passwords and what is typed into forms, for the profile of the page. The engine itself has the
// first off and the second on.
HRESULT put_filling(ICoreWebView2* web, bool passwords, bool forms) {
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    ComPtr<ICoreWebView2Profile6> profile6;
    HRESULT hr = web->QueryInterface(IID_PPV_ARGS(&web13));
    if (SUCCEEDED(hr)) hr = web13->get_Profile(&profile);
    if (SUCCEEDED(hr)) hr = profile.As(&profile6);
    if (FAILED(hr)) return hr;
    // Both are set, also when one fails.
    hr = profile6->put_IsPasswordAutosaveEnabled(passwords ? TRUE : FALSE);
    HRESULT second = profile6->put_IsGeneralAutofillEnabled(forms ? TRUE : FALSE);
    return FAILED(hr) ? hr : second;
}

// Makes the hidden view whose profile the waiting clears use, once; they are all told how it went.
void make_hidden(const std::shared_ptr<ProfileHold>& hold) {
    if (hold->making || !hold->env) return;
    auto fail_all = [hold] {
        hold->making = false;
        auto waiting = std::move(hold->waiting);
        hold->waiting.clear();
        for (auto& w : waiting) w(false);
    };
    HWND parent = make_hold_window();
    if (!parent) {
        fail_all();
        return;
    }
    hold->parent = parent;
    hold->making = true;
    auto alive = hold->alive;
    auto made = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [hold, alive](HRESULT result, ICoreWebView2Controller* c) -> HRESULT {
                if (!*alive) {
                    if (c) c->Close();
                    return S_OK;
                }
                hold->making = false;
                hold->profile.Reset();
                hold->from = nullptr;
                if (SUCCEEDED(result) && c) {
                    hold->controller = c;
                    c->put_IsVisible(FALSE);
                    // What its downloads are in: they end with the environment.
                    hold->origin = std::make_shared<Origin>();
                    hold->origin->controller = c;
                    hold->origin->env_alive = hold->alive;
                    ComPtr<ICoreWebView2> web;
                    if (SUCCEEDED(c->get_CoreWebView2(&web))) {
                        ComPtr<ICoreWebView2_19> web19;
                        if (SUCCEEDED(web.As(&web19))) web19->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
                        keep_profile(*hold, web.Get(), nullptr);
                        set_profile_folder(web.Get());
                        lock_retry_view(web.Get());
                        // The downloads of a retry (wv_downloads_retry) come to this view.
                        ComPtr<ICoreWebView2_4> web4;
                        if (SUCCEEDED(web.As(&web4))) {
                            std::weak_ptr<ProfileHold> w = hold;
                            web4->add_DownloadStarting(
                                Callback<ICoreWebView2DownloadStartingEventHandler>(
                                    [w](ICoreWebView2* from, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                                        auto h = w.lock();
                                        download_started(nullptr, from, args, h ? h->origin : nullptr);
                                        return S_OK;
                                    }).Get(),
                                &hold->download);
                        }
                    }
                }
                bool have = hold->profile != nullptr;
                auto waiting = std::move(hold->waiting);
                hold->waiting.clear();
                for (auto& w : waiting) w(have);
                // The browser is to end after all, or there is a view again.
                post([hold] {
                    if (hold->for_stay && !hold->making && (!hold->stays || has_view(hold, nullptr))) drop_hidden(*hold);
                });
                return S_OK;
            });
    HRESULT hr = E_NOINTERFACE;
    if (hold->priv) {
        ComPtr<ICoreWebView2Environment10> env10;
        ComPtr<ICoreWebView2ControllerOptions> opts;
        if (SUCCEEDED(hold->env.As(&env10)) && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(&opts)) && SUCCEEDED(opts->put_IsInPrivateModeEnabled(TRUE))) {
            hr = env10->CreateCoreWebView2ControllerWithOptions(parent, opts.Get(), made.Get());
        }
    } else {
        hr = hold->env->CreateCoreWebView2Controller(parent, made.Get());
    }
    if (FAILED(hr)) {
        DestroyWindow(parent);
        hold->parent = nullptr;
        fail_all();
    }
}

// Clears through the profile the hold has. A profile that came from a view may be dead (its view
// closed): then the hidden view's profile is used instead, once. finish gets the end.
void clear_with(const std::shared_ptr<ProfileHold>& hold, int32_t bits, int64_t from_ms, int64_t to_ms,
                const std::function<void(bool)>& finish, bool may_retry) {
    auto failed = [hold, bits, from_ms, to_ms, finish, may_retry] {
        if (!may_retry || hold->controller || !hold->env) {
            finish(false);
            return;
        }
        hold->profile.Reset();
        hold->from = nullptr;
        hold->waiting.push_back([hold, bits, from_ms, to_ms, finish](bool have) {
            if (have) clear_with(hold, bits, from_ms, to_ms, finish, false);
            else finish(false);
        });
        make_hidden(hold);
    };
    ComPtr<ICoreWebView2Profile2> profile2;
    if (!hold->profile || FAILED(hold->profile.As(&profile2))) {
        failed();
        return;
    }
    HRESULT hr = profile2->ClearBrowsingDataInTimeRange(static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(bits),
        static_cast<double>(from_ms) / 1000.0, static_cast<double>(to_ms) / 1000.0,
        Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
            [finish, failed](HRESULT result) -> HRESULT {
                if (SUCCEEDED(result)) finish(true);
                else failed();
                return S_OK;
            }).Get());
    if (FAILED(hr)) failed();
}

}  // namespace

bool env_takes_extensions(wv_env* env) {
    return env && !env->priv && !env->agent && env->extensions;
}

std::shared_ptr<bool> env_alive(wv_env* env) {
    return env->alive;
}

void env_profile(wv_env* env, std::function<void(ICoreWebView2Profile*)> fn) {
    auto hold = env->hold;
    auto alive = env->alive;
    hold->for_stay = false;
    hold->env = env->env;
    hold->alive = alive;
    if (have_profile(hold)) {
        fn(hold->profile.Get());
        return;
    }
    hold->waiting.push_back([hold, alive, fn](bool have) {
        if (*alive) fn(have ? hold->profile.Get() : nullptr);
    });
    make_hidden(hold);
}

void post_later(std::function<void()> fn) {
    post(std::move(fn));
}

// How long the proxy of an agent's browser stays once nothing holds it: the browser may be made again
// for the same folder while the one before it is still going, and must be told the same port.
const UINT NET_KEPT_MS = 30000;

// An environment's hold on the proxy of its folder.
struct NetHold {
    std::shared_ptr<AgentNet> net;
    explicit NetHold(std::shared_ptr<AgentNet> n) : net(std::move(n)) {}
    NetHold(const NetHold&) = delete;
    NetHold& operator=(const NetHold&) = delete;
    ~NetHold() {
        if (!agent_net_leave(net)) return;
        auto n = net;
        if (!set_timer(NET_KEPT_MS, [n] { agent_net_end(n); })) agent_net_end(n);
    }
};

namespace {
const std::shared_ptr<AgentNet>& net_of(wv_view* v) { return v->net->net; }

// What every environment's browser is started with besides its own arguments (wv_env_arguments).
std::wstring engine_arguments;

// Both lists of arguments in one. Of a switch given twice the engine takes the last only, so the lists of features to
// switch on, and of those to switch off, are joined.
std::wstring join_arguments(const std::wstring& a, const std::wstring& b) {
    std::wstring out, features[2];
    const wchar_t* names[2] = {L"--enable-features=", L"--disable-features="};
    std::wistringstream words(a + L" " + b);
    for (std::wstring word; words >> word;) {
        bool taken = false;
        for (int i = 0; i < 2 && !taken; i++) {
            size_t n = wcslen(names[i]);
            if (word.compare(0, n, names[i]) != 0) continue;
            taken = true;
            if (!features[i].empty()) features[i] += L",";
            features[i] += word.substr(n);
        }
        if (!taken) out += (out.empty() ? L"" : L" ") + word;
    }
    for (int i = 0; i < 2; i++) {
        if (!features[i].empty()) out += (out.empty() ? L"" : L" ") + (names[i] + features[i]);
    }
    return out;
}
}  // namespace

extern "C" {

int32_t wv_runtime_version(uint16_t* buffer, int32_t capacity) {
    LPWSTR version = nullptr;
    HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &version);
    if (FAILED(hr) || !version) {
        CoTaskMemFree(version);
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }
    size_t n = wcslen(version);
    if (!buffer || capacity < 0 || n >= static_cast<size_t>(capacity)) {
        hr = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    } else {
        memcpy(buffer, version, (n + 1) * sizeof(wchar_t));
        hr = S_OK;
    }
    CoTaskMemFree(version);
    return hr;
}

int32_t wv_env_arguments(const uint16_t* text) {
    engine_arguments = text ? std::wstring(wc(text)) : std::wstring();
    return S_OK;
}

int32_t wv_env_create(const uint16_t* data_dir, int32_t extensions_enabled, wv_env_ready_fn cb, void* user) {
    if (!cb) return E_INVALIDARG;
    HRESULT hr = thread_setup();
    if (FAILED(hr)) return hr;
    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (!options) return E_OUTOFMEMORY;
    ComPtr<ICoreWebView2EnvironmentOptions6> options6;
    hr = options.As(&options6);
    if (FAILED(hr)) return hr;
    // The same scheme for the normal, private and agent environments: one function, before any branch.
    ComPtr<ICoreWebView2EnvironmentOptions4> options4;
    hr = options.As(&options4);
    if (FAILED(hr)) return hr;
    hr = register_content_scheme(options4.Get());
    if (FAILED(hr)) return hr;
    // The reports of the engine's own crashes stay on this PC in every environment: the runtime does not hand them on.
    ComPtr<ICoreWebView2EnvironmentOptions3> options3;
    hr = options.As(&options3);
    if (SUCCEEDED(hr)) hr = options3->put_IsCustomCrashReportingEnabled(TRUE);
    if (FAILED(hr)) return hr;
    // Only a normal environment runs extensions: a private or an agent one has the engine's switch off.
    bool priv = (extensions_enabled & 4) != 0;
    bool agent = (extensions_enabled & 2) != 0 && !priv;
    bool extensions = (extensions_enabled & 1) && !priv && !agent;
    std::shared_ptr<NetHold> net;
    std::wstring arguments;
    hr = options6->put_AreBrowserExtensionsEnabled(extensions ? TRUE : FALSE);
    if (FAILED(hr)) return hr;
    if (priv) {
        // A private environment: no extensions. Nothing here stops a crash report being written; it is deleted
        // (see scrub_reports).
        arguments = L"--disable-logging --log-level=3";
    } else if (agent) {
        // An agent's environment: its pages sit in a window nobody sees, which the engine
        // would count as covered and stop painting (see wv_stage_create). They have no file pickers of scripts
        // (showOpenFilePicker and its kin): an agent chooses no files, and one that came up for its click would
        // stand on the user's screen.
        // Every connection goes through goodnet's own proxy (agent_net.cpp), those to this PC too, which a
        // browser would else make itself; and none that a proxy cannot carry is made (WebRTC's).
        std::shared_ptr<AgentNet> joined = agent_net_join(wc(data_dir));
        if (!joined) return HRESULT_FROM_WIN32(ERROR_NETWORK_UNREACHABLE);
        net = std::make_shared<NetHold>(joined);
        arguments = L"--disable-features=CalculateNativeWinOcclusion --disable-blink-features=FileSystemAccessLocal"
                    L" --webrtc-ip-handling-policy=disable_non_proxied_udp --proxy-bypass-list=<-loopback>"
                    L" --proxy-server=http://127.0.0.1:" + std::to_wstring(agent_net_port(joined));
    }
    arguments = join_arguments(engine_arguments, arguments);
#ifdef WVSHIM_TEST
    // The engine takes no arguments from the environment of a program that runs as administrator: a test's page would
    // be heard, and stop painting once something covers its window.
    wchar_t given[1024];
    DWORD given_n = GetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", given, 1024);
    if (given_n > 0 && given_n < 1024) arguments = join_arguments(arguments, given);
#endif
    if (!arguments.empty()) {
        hr = options->put_AdditionalBrowserArguments(arguments.c_str());
        if (FAILED(hr)) return hr;
    }
    std::wstring folder = wc(data_dir);
    auto once = std::make_shared<Once>();
    hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, wc(data_dir), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [cb, user, once, agent, priv, extensions, folder, net](HRESULT result, ICoreWebView2Environment* e) -> HRESULT {
                if (once->done) return S_OK;
                once->done = true;
                ComPtr<ICoreWebView2Environment> keep(e);
                post([cb, user, result, keep, agent, priv, extensions, folder, net] {
                    HRESULT hr = SUCCEEDED(result) && !keep ? E_POINTER : result;
                    wv_env* made = nullptr;
                    if (SUCCEEDED(hr)) {
                        made = new wv_env{keep};
                        made->agent = agent;
                        made->priv = priv;
                        made->extensions = extensions;
                        made->folder = folder;
                        made->net = net;
                    }
                    cb(user, made, hr);
                });
                return S_OK;
            }).Get());
    return started(hr, *once);
}

void wv_env_release(wv_env* env) {
    if (!env) return;
    *env->alive = false;
    drop_env_downloads(env->alive);
    drop_hold(*env->hold);
    if (env->hook->active) {
        env->hook->active = false;
        ComPtr<ICoreWebView2Environment5> env5;
        if (SUCCEEDED(env->env.As(&env5))) env5->remove_BrowserProcessExited(env->hook->token);
    }
    delete env;
}

int32_t wv_env_on_exit(wv_env* env, wv_env_exit_fn cb, void* user) {
    if (!env || !cb || env->hook->active) return E_INVALIDARG;
    ComPtr<ICoreWebView2Environment5> env5;
    HRESULT hr = env->env.As(&env5);
    if (FAILED(hr)) return hr;
    auto hook = env->hook;
    hr = env5->add_BrowserProcessExited(
        Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
            [cb, user, hook](ICoreWebView2Environment* sender, ICoreWebView2BrowserProcessExitedEventArgs* args) -> HRESULT {
                if (!hook->active) return S_OK;
                hook->active = false;
                COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND raw;
                int32_t kind = SUCCEEDED(args->get_BrowserProcessExitKind(&raw)) && raw == COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND_NORMAL ? 0 : 1;
                ComPtr<ICoreWebView2Environment5> sender5;
                if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&sender5)))) sender5->remove_BrowserProcessExited(hook->token);
                post([cb, user, kind] { cb(user, kind); });
                return S_OK;
            }).Get(),
        &hook->token);
    hook->active = SUCCEEDED(hr);
    return hr;
}

int32_t wv_env_process_infos(wv_env* env, wv_process_infos_fn cb, void* user) {
    if (!env || !cb) return E_INVALIDARG;
    ComPtr<ICoreWebView2Environment13> env13;
    HRESULT hr = env->env.As(&env13);
    if (FAILED(hr)) return hr;
    auto alive = env->alive;
    auto once = std::make_shared<Once>();
    hr = env13->GetProcessExtendedInfos(
        Callback<ICoreWebView2GetProcessExtendedInfosCompletedHandler>(
            [cb, user, alive, once](HRESULT result, ICoreWebView2ProcessExtendedInfoCollection* list) -> HRESULT {
                if (once->done) return S_OK;
                once->done = true;
                // The collections (processes, their frames) are COM objects of the engine's
                // that belong to this handler call. They are copied into plain ints here, and
                // only the ints are posted: the callback runs later on the host's loop, where
                // a COM pointer could be used after the call ended or from the wrong place.
                std::vector<int32_t> flat;
                HRESULT hr = result;
                if (SUCCEEDED(hr) && !list) hr = E_POINTER;
                UINT count = 0;
                if (SUCCEEDED(hr)) hr = list->get_Count(&count);
                for (UINT i = 0; SUCCEEDED(hr) && i < count; i++) {
                    ComPtr<ICoreWebView2ProcessExtendedInfo> extended;
                    ComPtr<ICoreWebView2ProcessInfo> info;
                    ComPtr<ICoreWebView2FrameInfoCollection> frames;
                    if (FAILED(list->GetValueAtIndex(i, &extended)) || FAILED(extended->get_ProcessInfo(&info))) continue;
                    INT32 pid = 0;
                    COREWEBVIEW2_PROCESS_KIND kind = COREWEBVIEW2_PROCESS_KIND_BROWSER;
                    if (FAILED(info->get_ProcessId(&pid)) || FAILED(info->get_Kind(&kind))) continue;
                    std::vector<int32_t> triples;
                    ComPtr<ICoreWebView2FrameInfoCollectionIterator> it;
                    if (SUCCEEDED(extended->get_AssociatedFrameInfos(&frames)) && frames && SUCCEEDED(frames->GetIterator(&it))) {
                        BOOL has = FALSE;
                        while (SUCCEEDED(it->get_HasCurrent(&has)) && has) {
                            ComPtr<ICoreWebView2FrameInfo> frame;
                            ComPtr<ICoreWebView2FrameInfo2> frame2;
                            if (SUCCEEDED(it->GetCurrent(&frame)) && SUCCEEDED(frame.As(&frame2))) {
                                UINT32 id = 0, parent_id = 0;
                                COREWEBVIEW2_FRAME_KIND frame_kind = COREWEBVIEW2_FRAME_KIND_UNKNOWN;
                                ComPtr<ICoreWebView2FrameInfo> parent;
                                if (SUCCEEDED(frame2->get_FrameId(&id)) && SUCCEEDED(frame2->get_FrameKind(&frame_kind))) {
                                    if (SUCCEEDED(frame2->get_ParentFrameInfo(&parent)) && parent) {
                                        ComPtr<ICoreWebView2FrameInfo2> parent2;
                                        if (SUCCEEDED(parent.As(&parent2))) parent2->get_FrameId(&parent_id);
                                    }
                                    triples.push_back(static_cast<int32_t>(id));
                                    triples.push_back(static_cast<int32_t>(parent_id));
                                    triples.push_back(static_cast<int32_t>(frame_kind));
                                }
                            }
                            BOOL more = FALSE;
                            if (FAILED(it->MoveNext(&more)) || !more) break;
                        }
                    }
                    flat.push_back(pid);
                    flat.push_back(static_cast<int32_t>(kind));
                    flat.push_back(static_cast<int32_t>(triples.size() / 3));
                    flat.insert(flat.end(), triples.begin(), triples.end());
                }
                if (FAILED(hr)) flat.clear();
                post([cb, user, alive, hr, flat = std::move(flat)] {
                    if (!*alive) return;
                    cb(user, flat.data(), static_cast<int32_t>(flat.size()), hr);
                });
                return S_OK;
            }).Get());
    return started(hr, *once);
}

int32_t wv_env_stay(wv_env* env, int32_t on) {
    if (!env || env->agent) return E_INVALIDARG;
    auto hold = env->hold;
    hold->alive = env->alive;
    hold->priv = env->priv;
    hold->stays = on != 0;
    if (!hold->stays && hold->for_stay && !hold->making) drop_hidden(*hold);
    return S_OK;
}

int32_t wv_env_fill(wv_env* env, int32_t passwords, int32_t forms) {
    if (!env || env->priv || env->agent) return E_INVALIDARG;
    auto hold = env->hold;
    hold->passwords = passwords != 0;
    hold->forms = forms != 0;
    // The views of a profile share it: the first that takes it has set it for all.
    HRESULT hr = S_OK;
    for (wv_view* o : all_views) {
        if (o->hold != hold || o->dead || o->closing) continue;
        hr = put_filling(o->web.Get(), hold->passwords, hold->forms);
        if (SUCCEEDED(hr)) break;
    }
    return hr;
}

int32_t wv_env_clear(wv_env* env, int32_t kinds, int64_t from_ms, int64_t to_ms, wv_env_clear_fn cb, void* user) {
    if (!env || !cb || env->priv || env->agent || (kinds & ~31) != 0 || kinds == 0 || from_ms < 0 || to_ms < from_ms) return E_INVALIDARG;
    int32_t bits = 0;
    if (kinds & WV_CLEAR_SITE_DATA) bits |= COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES | COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_SITE | COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_DOM_STORAGE;
    if (kinds & WV_CLEAR_CACHE) bits |= COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE;
    if (kinds & WV_CLEAR_DOWNLOADS) bits |= COREWEBVIEW2_BROWSING_DATA_KINDS_DOWNLOAD_HISTORY;
    if (kinds & WV_CLEAR_PASSWORDS) bits |= COREWEBVIEW2_BROWSING_DATA_KINDS_PASSWORD_AUTOSAVE;
    if (kinds & WV_CLEAR_FORMS) bits |= COREWEBVIEW2_BROWSING_DATA_KINDS_GENERAL_AUTOFILL;
    auto alive = env->alive;
    auto hold = env->hold;
    hold->for_stay = false;
    hold->env = env->env;
    hold->alive = alive;
    // The answer always goes through the message loop, and not after the release.
    std::function<void(bool)> finish = [cb, user, alive](bool ok) {
        post([cb, user, alive, ok] {
            if (*alive) cb(user, ok ? 1 : 0);
        });
    };
    if (have_profile(hold)) {
        clear_with(hold, bits, from_ms, to_ms, finish, true);
        return S_OK;
    }
    // No view gave a profile: a hidden one does.
    hold->waiting.push_back([hold, bits, from_ms, to_ms, finish](bool have) {
        if (have) clear_with(hold, bits, from_ms, to_ms, finish, false);
        else finish(false);
    });
    make_hidden(hold);
    return S_OK;
}

int32_t wv_view_frame_id(wv_view* view, uint32_t* id) {
    if (!usable(view) || !id) return E_INVALIDARG;
    ComPtr<ICoreWebView2_20> web20;
    HRESULT hr = view->web.As(&web20);
    if (FAILED(hr)) return hr;
    UINT32 value = 0;
    hr = web20->get_FrameId(&value);
    if (SUCCEEDED(hr)) *id = value;
    return hr;
}

// A browser that still ends (goodnet was started again at once) and was started with other arguments lets no view be
// made in its folder. Asking it again would keep it running, so its lock on the folder is watched every AGAIN_MS, for
// about 20 s, and the view is asked for again once that is gone.
const HRESULT BROWSER_ENDS = HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
const UINT AGAIN_MS = 50;
struct Again {
    std::function<void()> create;
    std::wstring lock;
    int tries = 400;
    // The answer clears create, which may come inside the call.
    void run() {
        std::function<void()> once = create;
        if (once) once();
    }
};

bool wait_for_browser(const std::shared_ptr<Again>& again) {
    if (!again->create || again->tries-- <= 0) return false;
    return set_timer(AGAIN_MS, [again] {
        if (GetFileAttributesW(again->lock.c_str()) == INVALID_FILE_ATTRIBUTES || !wait_for_browser(again)) again->run();
    }) != 0;
}

// Test hook: the options of the next private views cannot be made.
bool test_fail_private_options = false;

int32_t wv_view_create(wv_env* env, void* parent_hwnd, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user) {
    if (!env || !parent_hwnd || !events || !cb) return E_INVALIDARG;
    auto once = std::make_shared<Once>();
    std::wstring crash_dir = env->priv ? env->folder + L"\\EBWebView\\Crashpad\\reports" : std::wstring();
    // The profile of a normal view is kept for clears that find no view (see wv_env_clear).
    std::shared_ptr<ProfileHold> hold = env->priv || env->agent ? nullptr : env->hold;
    std::shared_ptr<ProfileHold> stay = env->agent ? nullptr : env->hold;
    std::shared_ptr<bool> env_alive = env->alive;
    bool agent_env = env->agent, top_ok = !env->priv;
    ComPtr<ICoreWebView2Environment> view_env = env->env;
    std::shared_ptr<NetHold> net = env->net;
    auto again = std::make_shared<Again>();
    again->lock = env->folder + L"\\EBWebView\\lockfile";
    HWND parent = static_cast<HWND>(parent_hwnd);
    auto handler = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
        [events, events_user, cb, user, once, crash_dir, hold, stay, env_alive, agent_env, top_ok, view_env, net, again, parent](HRESULT result, ICoreWebView2Controller* c) -> HRESULT {
            if (once->done) return S_OK;
            if (result == BROWSER_ENDS && *env_alive && IsWindow(parent) && wait_for_browser(again)) return S_OK;
            once->done = true;
            // It holds this handler.
            again->create = nullptr;
            ComPtr<ICoreWebView2Controller> keep(c);
            post([events, events_user, cb, user, result, keep, crash_dir, hold, stay, env_alive, agent_env, top_ok, view_env, net] {
                HRESULT hr = SUCCEEDED(result) && !keep ? E_POINTER : result;
                wv_view* v = nullptr;
                if (SUCCEEDED(hr)) hr = make_view(keep.Get(), events, events_user, &v, top_ok, agent_env, hold != nullptr);
                if (v) v->env = view_env;
                if (v) v->net = net;
                UINT32 browser = 0;
                if (v && net && SUCCEEDED(v->web->get_BrowserProcessId(&browser))) agent_net_engine(net->net, browser);
                if (v) v->crash_dir = crash_dir;
                if (v) v->origin->env_alive = env_alive;
                if (v && !agent_env) set_profile_folder(v->web.Get());
                if (v) v->hold = stay;
                // hold is null for a private and an agent's page, which keep nothing and are offered nothing.
                if (v) put_filling(v->web.Get(), hold && hold->passwords, hold && hold->forms);
                // The browser goes on by this view now.
                if (v && stay && stay->for_stay && !stay->making) drop_hidden(*stay);
                if (v && hold) keep_profile(*hold, v->web.Get(), v);
                cb(user, v, hr);
                // A file that waits for its security window may have had no view to show it in.
                if (v) dl_review_pending();
            });
            return S_OK;
        });
    HRESULT hr = E_NOINTERFACE;
    if (env->priv) {
        // A private page is InPrivate or it is not made: there is no other way to make it.
        ComPtr<ICoreWebView2Environment10> env10;
        ComPtr<ICoreWebView2ControllerOptions> opts;
        if (!test_fail_private_options && SUCCEEDED(env->env.As(&env10)) && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(&opts)) &&
            SUCCEEDED(opts->put_IsInPrivateModeEnabled(TRUE))) {
            hr = env10->CreateCoreWebView2ControllerWithOptions(static_cast<HWND>(parent_hwnd), opts.Get(), handler.Get());
        }
        return started(hr, *once);
    }
    if (env->agent) {
        // An agent's page is InPrivate: its cookies, storage and cache stay in memory.
        ComPtr<ICoreWebView2Environment10> env10;
        ComPtr<ICoreWebView2ControllerOptions> opts;
        if (SUCCEEDED(env->env.As(&env10)) && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(&opts)) &&
            SUCCEEDED(opts->put_IsInPrivateModeEnabled(TRUE))) {
            hr = env10->CreateCoreWebView2ControllerWithOptions(static_cast<HWND>(parent_hwnd), opts.Get(), handler.Get());
        }
    }
    if (FAILED(hr)) {
        again->create = [view_env, parent, handler] {
            HRESULT failed = view_env->CreateCoreWebView2Controller(parent, handler.Get());
            if (FAILED(failed)) handler->Invoke(failed, nullptr);
        };
        again->run();
        return S_OK;
    }
    return started(hr, *once);
}

int32_t wv_view_navigate(wv_view* view, const uint16_t* url) {
    if (!usable(view) || !url) return E_INVALIDARG;
    user_goes(view);
    nav_drop(view);
    // A page of a site with hidden parts begins only once the engine has the script that hides them, or they are seen first.
    std::wstring to = wc(url);
    if (hide_rules(view, to)) {
        hide_aim(view, to);
        if (view->hide_script_id.empty()) {
            view->nav_waits = to;
            std::shared_ptr<bool> alive = view->alive;
            view->nav_wait_timer = set_timer(HIDE_WAIT_MS, [view, alive] {
                if (*alive && !view->closing && !view->dead) nav_go(view);
            });
            return S_OK;
        }
    }
    return view->web->Navigate(to.c_str());
}

int32_t wv_view_go_back(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    user_goes(view);
    nav_drop(view);
    return view->web->GoBack();
}

int32_t wv_view_go_forward(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    user_goes(view);
    nav_drop(view);
    return view->web->GoForward();
}

int32_t wv_view_reload(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    user_goes(view);
    nav_drop(view);
    return view->web->Reload();
}

int32_t wv_view_stop(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    nav_drop(view);
    return view->web->Stop();
}

int32_t wv_view_set_bounds(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!usable(view)) return E_INVALIDARG;
    RECT r{x, y, x + w, y + h};
    return view->controller->put_Bounds(r);
}

int32_t wv_view_get_bounds(wv_view* view, int32_t* out) {
    if (!usable(view) || !out) return E_INVALIDARG;
    RECT r{};
    HRESULT hr = view->controller->get_Bounds(&r);
    if (FAILED(hr)) return hr;
    BOOL shown = FALSE;
    hr = view->controller->get_IsVisible(&shown);
    if (FAILED(hr)) return hr;
    out[0] = r.left;
    out[1] = r.top;
    out[2] = r.right - r.left;
    out[3] = r.bottom - r.top;
    out[4] = shown ? 1 : 0;
    return S_OK;
}

int32_t wv_view_parent_moved(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    return view->controller->NotifyParentWindowPositionChanged();
}

int32_t wv_view_set_parent(wv_view* view, void* parent_hwnd) {
    if (!usable(view) || !parent_hwnd) return E_INVALIDARG;
    HRESULT hr = view->controller->put_ParentWindow(static_cast<HWND>(parent_hwnd));
    if (FAILED(hr)) return hr;
    return view->controller->NotifyParentWindowPositionChanged();
}

int32_t wv_view_set_visible(wv_view* view, int32_t visible) {
    if (!usable(view)) return E_INVALIDARG;
    HRESULT hr = view->controller->put_IsVisible(visible ? TRUE : FALSE);
    if (SUCCEEDED(hr) && visible) post([] { dl_review_pending(); });
    return hr;
}

int32_t wv_view_set_memory_low(wv_view* view, int32_t low) {
    if (!usable(view)) return E_INVALIDARG;
    ComPtr<ICoreWebView2_19> web19;
    HRESULT hr = view->web.As(&web19);
    if (FAILED(hr)) return hr;
    return web19->put_MemoryUsageTargetLevel(low ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
}

int32_t wv_view_get_memory_low(wv_view* view) {
    if (!usable(view)) return -1;
    ComPtr<ICoreWebView2_19> web19;
    COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL level = COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL;
    if (FAILED(view->web.As(&web19)) || FAILED(web19->get_MemoryUsageTargetLevel(&level))) return -1;
    return level == COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW ? 1 : 0;
}

int32_t wv_view_set_muted(wv_view* view, int32_t muted) {
    if (!usable(view)) return E_INVALIDARG;
    bool was = view->muted;
    view->muted = muted != 0;
    HRESULT hr = put_muted(view);
    if (FAILED(hr)) view->muted = was;
    return hr;
}

int32_t wv_view_set_volume(wv_view* view, int32_t percent, int32_t next) {
    if (!usable(view) || view->agent_filter || percent < 0 || percent > WV_VOLUME_MOST) return E_INVALIDARG;
    // A view that never had another volume has nothing to take back.
    if (percent == 100 && !view->volume_used) return S_OK;
    view->volume_used = true;
    view->volume_next = percent;
    volume_sync(view);
    if (next) return S_OK;
    view->volume = percent;
    volume_mute(view, percent == 0);
    if (percent == 100 && !view->volume_here) return S_OK;
    view->volume_here = true;
    if (!view->goodnet_committed) volume_ask(view, L"set: " + std::to_wstring(percent), percent != 100);
    return S_OK;
}

int32_t wv_view_ask_volume(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    if (!view->volume_here || view->goodnet_committed) return S_FALSE;
    volume_ask(view, L"", view->volume != 100);
    return S_OK;
}

#ifdef WVSHIM_TEST
int32_t wv_view_test_volume(wv_view* view, int32_t step) {
    if (!usable(view)) return -1;
    if (step == 0) return view->volume_script_for;
    if (step == 1) return view->volume_here ? 1 : 0;
    if (step == 2 || step == 3) {
        view->volume_test_heard = step == 2;
        return 0;
    }
    if (step == 5) {
        ComPtr<ICoreWebView2_8> web8;
        BOOL on = FALSE;
        return SUCCEEDED(view->web.As(&web8)) && SUCCEEDED(web8->get_IsMuted(&on)) && on ? 1 : 0;
    }
    return -1;
}
#endif

int32_t wv_view_names(wv_view* view, int32_t on) {
    if (!usable(view)) return E_INVALIDARG;
    if (!view->names) return S_FALSE;
    view->names_on = on != 0;
    if (!on) view->names_list = 0;
    return S_OK;
}

int32_t wv_view_names_list(wv_view* view, int32_t frame, int32_t state) {
    if (!usable(view) || !view->names || state < 0 || state > 2) return E_INVALIDARG;
    bool was = view->names_list == 2;
    view->names_frame = frame;
    if (was != (state == 2)) names_lit(view, state == 2);
    view->names_list = state;
    return S_OK;
}

int32_t wv_view_names_say(wv_view* view, int32_t frame, const uint16_t* text) {
    if (!usable(view) || !text || !view->names) return E_INVALIDARG;
    return names_say(view, frame, reinterpret_cast<const wchar_t*>(text));
}

int32_t wv_view_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!usable(view)) return 0;
    HWND parent = nullptr;
    RECT b{};
    if (FAILED(view->controller->get_ParentWindow(&parent)) || FAILED(view->controller->get_Bounds(&b))) return 0;
    POINT at{b.left + x, b.top + y};
    ClientToScreen(parent, &at);
    struct Scan {
        DWORD pid;
        RECT want;
        std::vector<HWND> found;
    } scan{engine_pid(view), {at.x, at.y, at.x + w, at.y + h}, {}};
    if (scan.pid == 0) return 0;
    // The engine's lists have an owner, which engine_windows leaves out.
    EnumWindows([](HWND o, LPARAM p) -> BOOL {
        Scan* s = reinterpret_cast<Scan*>(p);
        DWORD pid = 0;
        wchar_t cls[32] = {};
        RECT r{}, both{};
        GetWindowThreadProcessId(o, &pid);
        if (pid == s->pid && IsWindowVisible(o) && GetWindowRect(o, &r) && IntersectRect(&both, &r, &s->want) &&
            GetClassNameW(o, cls, 32) > 0 && wcscmp(cls, L"Chrome_WidgetWin_1") == 0) {
            s->found.push_back(o);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&scan));
    if (scan.found.empty()) return 0;
    HWND picture = picture_window(scan.pid);
    for (HWND o : scan.found) {
        if (o != picture && !pip_claimed_by_any(o)) return 1;
    }
    return 0;
}

#ifdef WVSHIM_TEST
void wv_test_names_mouse(int32_t x, int32_t y) {
    g_names_mouse_set = x >= 0;
    g_names_mouse = POINT{x, y};
}
#endif

int32_t wv_view_stop_capture(wv_view* view, int32_t what) {
    if (!usable(view)) return E_INVALIDARG;
    HRESULT hr = S_OK;
    for (int32_t bit : {BUSY_CAMERA, BUSY_MICROPHONE}) {
        if (!(what & bit)) continue;
        const wchar_t* say = bit == BUSY_CAMERA ? STOP_CAMERA : STOP_MICROPHONE;
        if (view->live_top & bit) {
            HRESULT r = view->web->ExecuteScript(ear_call(view, say).c_str(), nullptr);
            if (FAILED(r)) hr = r;
        }
        for (auto& h : view->frames) {
            if (!(h->live & bit)) continue;
            ComPtr<ICoreWebView2Frame2> f2;
            HRESULT r = h->frame.As(&f2);
            if (SUCCEEDED(r)) r = f2->ExecuteScript(ear_call(view, say).c_str(), nullptr);
            if (FAILED(r)) hr = r;
        }
    }
    return hr;
}

int32_t wv_test_env_flags(wv_env* env) {
    if (!env) return -1;
    return (env->extensions ? 1 : 0) | (env->agent ? 2 : 0) | (env->priv ? 4 : 0);
}

void wv_test_fail_private_options(int32_t on) {
    test_fail_private_options = on != 0;
}

void wv_test_made_up_screen(void) {
#ifdef WVSHIM_TEST
    made_up_screen = true;
#endif
}

int32_t wv_view_filling(wv_view* view) {
    if (!usable(view)) return -1;
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    ComPtr<ICoreWebView2Profile6> profile6;
    BOOL passwords = FALSE, forms = FALSE;
    if (FAILED(view->web.As(&web13)) || FAILED(web13->get_Profile(&profile)) || FAILED(profile.As(&profile6)) ||
        FAILED(profile6->get_IsPasswordAutosaveEnabled(&passwords)) || FAILED(profile6->get_IsGeneralAutofillEnabled(&forms))) {
        return -1;
    }
    return (passwords ? 1 : 0) | (forms ? 2 : 0);
}

int32_t wv_view_is_private(wv_view* view) {
    if (!usable(view)) return -1;
    ComPtr<ICoreWebView2_13> web13;
    ComPtr<ICoreWebView2Profile> profile;
    if (FAILED(view->web.As(&web13)) || FAILED(web13->get_Profile(&profile))) return -1;
    BOOL on = FALSE;
    if (FAILED(profile->get_IsInPrivateModeEnabled(&on))) return -1;
    return on ? 1 : 0;
}

namespace {
HICON mark_icon = nullptr;
std::map<HWND, bool> marked;
}

int32_t wv_taskbar_set_icon(void* hicon) {
    if (mark_icon) {
        DestroyIcon(mark_icon);
        mark_icon = nullptr;
    }
    if (!hicon) return S_OK;
    mark_icon = CopyIcon(static_cast<HICON>(hicon));
    return mark_icon ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

int32_t wv_taskbar_mark(void* hwnd, int32_t on, const uint16_t* description) {
    HWND w = static_cast<HWND>(hwnd);
    if (!w) return E_INVALIDARG;
    if (on && !mark_icon) return E_FAIL;
    if (on) marked[w] = true; else marked.erase(w);
    HRESULT hr = thread_setup();
    if (FAILED(hr)) return hr;
    ComPtr<ITaskbarList3> list;
    hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&list));
    if (FAILED(hr)) return hr;
    hr = list->HrInit();
    if (FAILED(hr)) return hr;
    return list->SetOverlayIcon(w, on ? mark_icon : nullptr, on && description ? wc(description) : L"");
}

int32_t wv_test_taskbar_marked(void* hwnd) {
    auto it = marked.find(static_cast<HWND>(hwnd));
    return it != marked.end() && it->second ? 1 : 0;
}
int32_t wv_view_set_download_dir(wv_view* view, const uint16_t* dir) {
    if (!usable(view)) return E_INVALIDARG;
    view->download_dir = dir ? std::wstring(wc(dir)) : std::wstring();
    return S_OK;
}

int32_t wv_view_set_background(wv_view* view, uint32_t argb) {
    if (!usable(view)) return E_INVALIDARG;
    view->base = argb;
    return put_base(view);
}

int32_t wv_profile_get_color_scheme(wv_view* view) {
    if (!usable(view)) return -1;
    ComPtr<ICoreWebView2_13> web13;
    if (FAILED(view->web.As(&web13))) return -1;
    ComPtr<ICoreWebView2Profile> profile;
    if (FAILED(web13->get_Profile(&profile))) return -1;
    COREWEBVIEW2_PREFERRED_COLOR_SCHEME scheme = COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO;
    if (FAILED(profile->get_PreferredColorScheme(&scheme))) return -1;
    return static_cast<int32_t>(scheme);
}

int32_t wv_profile_set_color_scheme(wv_view* view, int32_t scheme) {
    if (!usable(view) || scheme < 0 || scheme > 2) return E_INVALIDARG;
    ComPtr<ICoreWebView2_13> web13;
    HRESULT hr = view->web.As(&web13);
    if (FAILED(hr)) return hr;
    ComPtr<ICoreWebView2Profile> profile;
    hr = web13->get_Profile(&profile);
    if (FAILED(hr)) return hr;
    return profile->put_PreferredColorScheme(static_cast<COREWEBVIEW2_PREFERRED_COLOR_SCHEME>(scheme));
}

// The view's profile as the permission calls need it: its profile, as ICoreWebView2Profile4.
static HRESULT view_profile4(wv_view* view, ComPtr<ICoreWebView2Profile4>& profile4) {
    ComPtr<ICoreWebView2_13> web13;
    HRESULT hr = view->web.As(&web13);
    if (FAILED(hr)) return hr;
    ComPtr<ICoreWebView2Profile> profile;
    hr = web13->get_Profile(&profile);
    if (FAILED(hr)) return hr;
    return profile.As(&profile4);
}

// An origin without its trailing slashes: the engine names one "https://example.com/", a caller
// gives "https://example.com".
std::wstring without_slashes(std::wstring s) {
    while (!s.empty() && s.back() == L'/') s.pop_back();
    return s;
}

int32_t wv_view_permissions(wv_view* view, const uint16_t* origin, wv_permissions_fn cb, void* user) {
    if (!usable(view) || !origin || !cb) return E_INVALIDARG;
    ComPtr<ICoreWebView2Profile4> profile4;
    HRESULT hr = view_profile4(view, profile4);
    if (FAILED(hr)) return hr;
    // The engine's list holds every origin of the profile: the ones of origin are copied into
    // plain ints here, and only those are posted.
    std::wstring want = without_slashes(reinterpret_cast<const wchar_t*>(origin));
    auto alive = view->alive;
    auto once = std::make_shared<Once>();
    hr = profile4->GetNonDefaultPermissionSettings(
        Callback<ICoreWebView2GetNonDefaultPermissionSettingsCompletedHandler>(
            [cb, user, alive, once, want](HRESULT result, ICoreWebView2PermissionSettingCollectionView* list) -> HRESULT {
                if (once->done) return S_OK;
                once->done = true;
                std::vector<int32_t> flat;
                HRESULT hr = result;
                if (SUCCEEDED(hr) && !list) hr = E_POINTER;
                UINT count = 0;
                if (SUCCEEDED(hr)) hr = list->get_Count(&count);
                for (UINT i = 0; SUCCEEDED(hr) && i < count; i++) {
                    ComPtr<ICoreWebView2PermissionSetting> setting;
                    if (FAILED(list->GetValueAtIndex(i, &setting))) continue;
                    LPWSTR text = nullptr;
                    bool same = SUCCEEDED(setting->get_PermissionOrigin(&text)) && text && want == without_slashes(text);
                    CoTaskMemFree(text);
                    if (!same) continue;
                    COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
                    COREWEBVIEW2_PERMISSION_STATE state = COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
                    if (FAILED(setting->get_PermissionKind(&kind)) || FAILED(setting->get_PermissionState(&state))) continue;
                    flat.push_back(static_cast<int32_t>(kind));
                    flat.push_back(static_cast<int32_t>(state));
                }
                if (FAILED(hr)) flat.clear();
                post([cb, user, alive, hr, flat = std::move(flat)] {
                    if (!*alive) return;
                    cb(user, flat.data(), static_cast<int32_t>(flat.size()), hr);
                });
                return S_OK;
            }).Get());
    return started(hr, *once);
}

int32_t wv_view_set_permission(wv_view* view, int32_t kind, const uint16_t* origin, int32_t state, wv_permission_set_fn cb, void* user) {
    if (!usable(view) || !origin || !cb || kind < 1 || kind > COREWEBVIEW2_PERMISSION_KIND_PERSISTENT_STORAGE || state < 0 || state > 2) return E_INVALIDARG;
    ComPtr<ICoreWebView2Profile4> profile4;
    HRESULT hr = view_profile4(view, profile4);
    if (FAILED(hr)) return hr;
    auto alive = view->alive;
    auto once = std::make_shared<Once>();
    hr = profile4->SetPermissionState(static_cast<COREWEBVIEW2_PERMISSION_KIND>(kind), reinterpret_cast<LPCWSTR>(origin),
        static_cast<COREWEBVIEW2_PERMISSION_STATE>(state),
        Callback<ICoreWebView2SetPermissionStateCompletedHandler>(
            [cb, user, alive, once](HRESULT result) -> HRESULT {
                if (once->done) return S_OK;
                once->done = true;
                int32_t ok = SUCCEEDED(result) ? 1 : 0;
                post([cb, user, alive, ok] {
                    if (*alive) cb(user, ok);
                });
                return S_OK;
            }).Get());
    return started(hr, *once);
}

int32_t wv_view_set_zoom(wv_view* view, double factor) {
    if (!usable(view) || !(factor >= 0.25 && factor <= 5.0)) return E_INVALIDARG;
    HRESULT hr = view->controller->put_ZoomFactor(factor);
    if (FAILED(hr)) return hr;
    // WebView2 raises ZoomFactorChanged only for the user's own zooming.
    double now = factor;
    view->controller->get_ZoomFactor(&now);
    send_later(view, WV_EVENT_ZOOM, per_mille(now));
    return S_OK;
}

int32_t wv_view_print_ui(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    ComPtr<ICoreWebView2_16> web16;
    HRESULT hr = view->web.As(&web16);
    if (FAILED(hr)) return hr;
    return web16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_BROWSER);
}

void wv_watch_script(const uint16_t* script, const uint16_t* tag) {
    watch_text = script ? wc(script) : L"";
    watch_tag = tag ? wc(tag) : L"";
}

int32_t wv_view_watch(wv_view* view, int32_t on) {
    if (!usable(view)) return E_INVALIDARG;
    if (view->watch_on == (on != 0)) return S_OK;
    if (on && watch_text.empty()) return E_FAIL;
    view->watch_on = on != 0;
    if (on) {
        put_watch_first(view);
        return S_OK;
    }
    view->watch_early = false;
    if (!view->watch_script_id.empty()) view->web->RemoveScriptToExecuteOnDocumentCreated(view->watch_script_id.c_str());
    view->watch_script_id.clear();
    return S_OK;
}

int32_t wv_hide_rules(int32_t book, const uint16_t* site, const uint16_t* rules) {
    if (!book || !site || !*site) return E_INVALIDARG;
    std::wstring name = wc(site), text = rules ? wc(rules) : L"";
    if (!text.empty()) {
        hide_books[book][name] = text;
    } else {
        auto sites = hide_books.find(book);
        if (sites == hide_books.end() || !sites->second.erase(name)) return S_FALSE;
        if (sites->second.empty()) hide_books.erase(sites);
    }
    for (wv_view* v : all_views) {
        if (!usable(v) || v->hide_book != book) continue;
        std::wstring here = hide_here(v);
        hide_aim(v, v->nav_url.empty() ? here : v->nav_url);
        if (hide_site(here) == name && (!text.empty() || !v->hide.id.empty())) hide_call(v, 0, L"rules(" + (text.empty() ? L"[]" : text) + L")");
    }
    return S_OK;
}

int32_t wv_view_hide_book(wv_view* view, int32_t book) {
    if (!usable(view) || view->agent_filter) return E_INVALIDARG;
    view->hide_book = book;
    return S_OK;
}

int32_t wv_view_hide_call(wv_view* view, int32_t id, const uint16_t* call) {
    if (!usable(view) || view->agent_filter || id <= 0 || !call || view->goodnet_committed) return E_INVALIDARG;
    hide_call(view, id, wc(call));
    return S_OK;
}

#ifdef WVSHIM_TEST
void wv_test_top_late(int32_t ms) {
    test_top_late = ms;
}

void wv_test_hide_late(int32_t ms) {
    test_hide_late = ms < 0 ? 0 : static_cast<UINT>(ms);
}

int32_t wv_view_test_hide(wv_view* view, int32_t step) {
    if (!usable(view)) return -1;
    return (step == 0 ? view->hide_on : !view->hide.id.empty()) ? 1 : 0;
}

int32_t wv_view_test_news(wv_view* view) {
    return usable(view) && !view->news.id.empty() ? 1 : 0;
}
#endif

int32_t wv_view_news_call(wv_view* view, int32_t id, const uint16_t* call) {
    if (!usable(view) || view->agent_filter || id <= 0 || !call || view->goodnet_committed) return E_INVALIDARG;
    world_call(view, &view->news, id, wc(call));
    return S_OK;
}

int32_t wv_view_news_end(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    ScriptWorld* w = &view->news;
    w->turn++;
    for (auto& c : w->calls) {
        if (c.first) send_later_text(view, WV_EVENT_NEWS_SAID, c.first, L"");
    }
    w->calls.clear();
    if (w->id.empty()) return S_FALSE;
    std::wstring run = L"{\"expression\":\"globalThis.goodnetNews?.stop(); delete globalThis.goodnetNews; 0\",\"contextId\":" + w->id + L"}";
    dev_fire(view, std::wstring(), L"Runtime.evaluate", run.c_str());
    w->id.clear();
    return S_OK;
}

int32_t wv_plus_key(int32_t vk, int32_t mods) {
    return static_cast<int32_t>(plus_key(static_cast<UINT>(vk), mods));
}

int32_t wv_view_find_ui(wv_view* view, int32_t show) {
    if (!usable(view)) return E_INVALIDARG;
    ComPtr<ICoreWebView2_28> web28;
    ComPtr<ICoreWebView2_2> web2;
    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2Environment15> env15;
    ComPtr<ICoreWebView2FindOptions> options;
    ComPtr<ICoreWebView2Find> find;
    HRESULT hr = view->web.As(&web28);
    if (SUCCEEDED(hr)) hr = view->web.As(&web2);
    if (SUCCEEDED(hr)) hr = web2->get_Environment(&env);
    if (SUCCEEDED(hr)) hr = env.As(&env15);
    if (SUCCEEDED(hr)) hr = env15->CreateFindOptions(&options);
    // With no word to look for the bar only shows.
    if (SUCCEEDED(hr)) hr = options->put_FindTerm(L"");
    if (SUCCEEDED(hr)) hr = web28->get_Find(&find);
    if (FAILED(hr)) return hr;
    // A session that is there already would only go on to its next match, with the keyboard left where it is.
    hr = find->Stop();
    if (!show) return hr;
    return find->Start(options.Get(), Callback<ICoreWebView2FindStartCompletedHandler>([](HRESULT) -> HRESULT { return S_OK; }).Get());
}

int32_t wv_view_set_accelerators(wv_view* view, const int32_t* keys, int32_t count) {
    if (!usable(view) || count < 0 || (count > 0 && !keys)) return E_INVALIDARG;
    for (int32_t i = 0; i < count; i++) {
        int32_t command = (keys[i] >> 24) & 0xFF;
        if (command < 1 || command > 127 || ((keys[i] >> 16) & 0xF0)) return E_INVALIDARG;
    }
    view->keys.assign(keys, keys + count);
    return S_OK;
}

int32_t wv_view_leave_full_screen(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    leave_fullscreen(view);
    return S_OK;
}

void wv_watch_top(int32_t on) {
    if (top_wanted == (on != 0)) return;
    top_wanted = on != 0;
    for (wv_view* v : all_views) {
        if (!usable(v)) continue;
        if (on) start_top(v);
        else stop_top(v);
    }
}

int32_t wv_online(void) {
    // NL_NETWORK_CONNECTIVITY_HINT begins with its level: 1 none, 2 local only. Windows 10 before 2004 does not have it.
    using Ask = DWORD(WINAPI*)(void*);
    static Ask ask = reinterpret_cast<Ask>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"iphlpapi.dll"), "GetNetworkConnectivityHint")));
    int32_t hint[16] = {};
    return !ask || ask(hint) != NO_ERROR || (hint[0] != 1 && hint[0] != 2);
}

int32_t wv_view_cancel_alt(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    view->alt_alone = false;
    return S_OK;
}

#ifdef WVSHIM_TEST
int32_t wv_view_test_alt(wv_view* view, int32_t step) {
    if (!usable(view)) return E_INVALIDARG;
    switch (step) {
    case 0: alt_key(view, true, false, WV_MOD_ALT); return 0;
    case 1: case 2: focus_changed(view); return 0;
    case 3: return alt_key(view, false, true, WV_MOD_ALT) ? 1 : 0;
    }
    return E_INVALIDARG;
}

int32_t wv_view_test_key(wv_view* view, int32_t step, int32_t arg) {
    if (!usable(view)) return E_INVALIDARG;
    switch (step) {
    case 0: {
        int32_t mods = ((arg & 32) ? 0 : WV_MOD_CTRL) | ((arg & 1) ? WV_MOD_ALT : 0) | ((arg & 4) ? WV_MOD_SHIFT : 0);
        bool open = view->nav_open;
        if (arg & 16) view->nav_open = true;
        bool kept = accelerator_step(view, (arg & 32) ? VK_F1 : (arg & 64) ? 'S' : 'K', true, (arg & 2) != 0, mods, (arg & 8) != 0);
        view->nav_open = open;
        return kept ? 1 : 0;
    }
    case 1: {
        if (arg != L'U' && arg != L'H' && arg != L'S') return E_INVALIDARG;
        std::wstring s = std::wstring(KEY_PREFIX) + view->key_nonce + L":" + static_cast<wchar_t>(arg);
        key_reported(view, s.c_str());
        return 0;
    }
    case 2: return static_cast<int32_t>(view->key_us);
    case 3: {
        // The same letter with the click and device scripts' nonce, which a page that got hold of
        // one of those reports would have: refused.
        if (arg != L'U' && arg != L'H' && arg != L'S') return E_INVALIDARG;
        std::wstring s = std::wstring(KEY_PREFIX) + view->nonce + L":" + static_cast<wchar_t>(arg);
        key_reported(view, s.c_str());
        return 0;
    }
    case 4: {
        // Takes the key script off the next documents (arg 0) or puts it back (arg 1); 1 when it is on.
        if (arg == 0 && !view->key_script_id.empty()) {
            view->web->RemoveScriptToExecuteOnDocumentCreated(view->key_script_id.c_str());
            view->key_script_id.clear();
        } else if (arg == 1 && view->key_script_id.empty()) {
            view->web->AddScriptToExecuteOnDocumentCreated(
                key_script(view->key_nonce).c_str(),
                Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                    [view](HRESULT, LPCWSTR id) -> HRESULT {
                        if (id) view->key_script_id = id;
                        return S_OK;
                    }).Get());
        }
        return view->key_script_id.empty() ? 0 : 1;
    }
    }
    return E_INVALIDARG;
}

void wv_test_layout(int32_t plus, int32_t plus_types, int32_t equals_types) {
    g_layout_set = plus >= 0;
    g_layout_plus = plus > 0;
    g_layout_keys[0] = static_cast<SHORT>(plus_types);
    g_layout_keys[1] = static_cast<SHORT>(equals_types);
}

int32_t wv_view_test_keys_seen(wv_view* view, int32_t* out, int32_t count) {
    if (!usable(view) || !out || count < 0) return 0;
    int32_t n = static_cast<int32_t>((std::min)(static_cast<size_t>(count), view->keys_seen.size()));
    std::copy(view->keys_seen.begin(), view->keys_seen.begin() + n, out);
    view->keys_seen.clear();
    return n;
}

int32_t wv_view_test_end_nav(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    bool open = view->nav_open;
    view->nav_open = false;
    return open ? 1 : 0;
}

int32_t wv_view_test_accelerator(wv_view* view, int32_t vk, int32_t mods, int32_t post) {
    if (!usable(view) || vk < 0 || vk > 0xFF || (mods & ~7)) return E_INVALIDARG;
    int32_t e = find_key(view, static_cast<UINT>(vk), mods);
    if (!e) return 0;
    if (post && !accelerator_step(view, static_cast<UINT>(vk), true, false, mods, false)) return 0;
    return (e >> 24) & 0x7F;
}

// The child id of "Back to tab" in the window that stands in for the picture's.
static const LONG PICTURE_TEST_BACK = 36;

// A window of the engine's class, off-screen and never active, in this process.
static HWND wv_test_stand_in(DWORD more) {
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(&__ImageBase);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.lpszClassName = L"Chrome_WidgetWin_1";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | more, L"Chrome_WidgetWin_1", L"about:blank", WS_POPUP,
                             -32000, -32000, 8, 8, nullptr, nullptr, inst, nullptr);
    if (!w) return nullptr;
    ShowWindow(w, SW_SHOWNOACTIVATE);
    pip_stand_ins.push_back(w);
    return w;
}

int32_t wv_view_test_pip(wv_view* view, int32_t step, int32_t letter) {
    if (!usable(view)) return E_INVALIDARG;
    switch (step) {
    case 0: case 1: {
        if (letter < L'a' || letter > L'z') return E_INVALIDARG;
        FrameHook* from = nullptr;
        if (step == 1) {
            if (view->frames.empty()) return E_INVALIDARG;
            from = view->frames[0].get();
        }
        std::wstring s = std::wstring(BUSY_PREFIX) + view->nonce + L":" + static_cast<wchar_t>(letter);
        busy_reported(view, s.c_str(), from);
        return 0;
    }
    case 2:
        view->pip_test_pid = GetCurrentProcessId();
        return 0;
    case 3: {
        return wv_test_stand_in(0) ? 1 : HRESULT_FROM_WIN32(GetLastError());
    }
    case 4: {
        int32_t n = 0;
        for (HWND w : pip_stand_ins) {
            if (IsWindow(w)) n++;
        }
        return n;
    }
    case 5:
        for (HWND w : pip_stand_ins) {
            if (IsWindow(w)) DestroyWindow(w);
        }
        pip_stand_ins.clear();
        view->pip_test_pid = 0;
        return 0;
    case 6: {
        HWND w = wv_test_stand_in(WS_EX_TOPMOST);
        if (!w) return HRESULT_FROM_WIN32(GetLastError());
        SetPropW(w, PICTURE_TEST_BUTTON, reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(PICTURE_TEST_BACK)));
        return 1;
    }
    case 7: {
        if (pip_stand_ins.empty() || !IsWindow(pip_stand_ins.back())) return E_INVALIDARG;
        HWND w = pip_stand_ins.back();
        picture_test_enter = letter == L'e';
        if (letter == L'b') NotifyWinEvent(EVENT_OBJECT_STATECHANGE, w, OBJID_CLIENT, PICTURE_TEST_BACK);
        if (letter == L'c') NotifyWinEvent(EVENT_OBJECT_STATECHANGE, w, OBJID_CLIENT, PICTURE_TEST_BACK + 1);
        if (letter == L'e') NotifyWinEvent(EVENT_OBJECT_FOCUS, w, OBJID_CLIENT, PICTURE_TEST_BACK);
        ShowWindow(w, SW_HIDE);
        return 0;
    }
    }
    return E_INVALIDARG;
}

int32_t wv_test_engine_list(wv_view* view, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (x < 0) return wv_view_test_pip(view, 5, 0);
    wv_view_test_pip(view, 2, 0);
    HWND made = wv_test_stand_in(0), parent = nullptr;
    if (!made || FAILED(view->controller->get_ParentWindow(&parent))) return E_FAIL;
    SetWindowLongPtrW(made, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(GetAncestor(parent, GA_ROOT)));
    POINT at{x, y};
    ClientToScreen(parent, &at);
    // Only where the test's own window is: off every display.
    if (MonitorFromPoint(at, MONITOR_DEFAULTTONULL)) return E_FAIL;
    SetWindowPos(made, nullptr, at.x, at.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return S_OK;
}

int32_t wv_test_picture_fit(const int32_t* r, int32_t* out) {
    RECT kept{r[0], r[1], r[2], r[3]}, now{r[4], r[5], r[6], r[7]}, work{r[8], r[9], r[10], r[11]};
    RECT to = picture_fit(kept, {now.right - now.left, now.bottom - now.top}, work);
    out[0] = to.left;
    out[1] = to.top;
    out[2] = to.right;
    out[3] = to.bottom;
    return picture_moved(kept, now) ? 1 : 0;
}

int32_t wv_test_picture_button(const uint16_t* name, int32_t x, int32_t y, int32_t side, int32_t w, int32_t h) {
    return picture_back_button(name ? wc(name) : nullptr, {x, y, x + side, y + side}, {0, 0, w, h}) ? 1 : 0;
}
#endif

int32_t wv_view_move_focus(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    return view->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

int32_t wv_new_window_info(wv_view* view, int32_t request, wv_new_window* out) {
    if (!usable(view) || !out) return E_INVALIDARG;
    auto it = view->windows.find(request);
    if (it == view->windows.end()) return E_INVALIDARG;
    *out = it->second.info;
    return S_OK;
}

int32_t wv_new_window_open(wv_view* view, int32_t request, wv_view* target) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->windows.find(request);
    if (it == view->windows.end()) return E_INVALIDARG;
    HeldWindow w = it->second;
    view->windows.erase(it);
    HRESULT hr = usable(target) ? w.args->put_NewWindow(target->web.Get()) : E_INVALIDARG;
    if (usable(target) && (w.info.popup || w.info.has_size)) target->popup_of = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(view));
    w.args->put_Handled(TRUE);
    w.deferral->Complete();
    return hr;
}

int32_t wv_new_window_default(wv_view* view, int32_t request) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->windows.find(request);
    if (it == view->windows.end()) return E_INVALIDARG;
    HeldWindow w = it->second;
    view->windows.erase(it);
    w.args->put_Handled(FALSE);
    w.deferral->Complete();
    return S_OK;
}

int32_t wv_new_window_block(wv_view* view, int32_t request) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->windows.find(request);
    if (it == view->windows.end()) return E_INVALIDARG;
    HeldWindow w = it->second;
    view->windows.erase(it);
    block_window(w);
    return S_OK;
}

int32_t wv_dialog_kind(wv_view* view, int32_t request) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->dialogs.find(request);
    if (it == view->dialogs.end()) return E_INVALIDARG;
    return it->second.kind;
}

int32_t wv_dialog_text(wv_view* view, int32_t request, int32_t which, uint16_t* buffer, int32_t capacity) {
    if (!usable(view) || !buffer || capacity < 1 || which < 0 || which > 1) return E_INVALIDARG;
    auto it = view->dialogs.find(request);
    if (it == view->dialogs.end()) return E_INVALIDARG;
    const std::wstring& s = which == 0 ? it->second.uri : it->second.default_text;
    if (s.size() >= static_cast<size_t>(capacity)) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    memcpy(buffer, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
    return S_OK;
}

int32_t wv_dialog_answer(wv_view* view, int32_t request, int32_t accept, const uint16_t* text) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->dialogs.find(request);
    if (it == view->dialogs.end()) return E_INVALIDARG;
    HeldDialog d = it->second;
    view->dialogs.erase(it);
    if (accept) {
        if (d.kind == 2) d.args->put_ResultText(text ? wc(text) : d.default_text.c_str());
        d.args->Accept();
    } else if (d.kind == 3 && view->probing) {
        // A page that kept its visitor: no navigation follows.
        view->probing = false;
        send_later(view, WV_EVENT_LEAVE, 0);
    }
    d.deferral->Complete();
    return S_OK;
}

int32_t wv_permission_kind(wv_view* view, int32_t request) {
    if (!view) return -1;
    auto it = view->permissions.find(request);
    return it == view->permissions.end() ? -1 : static_cast<int32_t>(it->second.kind);
}

int32_t wv_permission_answer(wv_view* view, int32_t request, int32_t allow, int32_t save) {
    if (!usable(view)) return E_INVALIDARG;
    auto it = view->permissions.find(request);
    if (it == view->permissions.end()) return E_INVALIDARG;
    HeldPermission h = it->second;
    view->permissions.erase(it);
    // The answer about more downloads is the page's, never the site's. Those that wait for it go on.
    if (h.kind == COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS) {
        view->auto_say = allow ? wv_view::AutoSay::Yes : wv_view::AutoSay::No;
        save = 0;
        std::vector<HeldDownload> held;
        if (allow) held.swap(view->auto_held);
        for (auto& d : held) {
            download_started(view, view->web.Get(), d.args.Get(), nullptr, false, std::wstring(), false, std::addressof(d.deferral));
            if (d.deferral) d.deferral->Complete();
        }
        cancel_held_downloads(view);
        if (!h.args) return S_OK;
    }
    // A private window's answer, or a dismissal, is not stored: the engine is told before the state is set.
    if (!save) {
        ComPtr<ICoreWebView2PermissionRequestedEventArgs3> args3;
        if (SUCCEEDED(h.args->QueryInterface(IID_PPV_ARGS(&args3)))) args3->put_SavesInProfile(FALSE);
    }
    h.args->put_State(allow ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
    h.deferral->Complete();
    return S_OK;
}

int32_t wv_context_menu_answer(wv_view* view, int32_t request, int32_t command) {
    if (!view) return E_INVALIDARG;
    auto it = view->menus.find(request);
    if (it == view->menus.end()) return E_INVALIDARG;
    HeldMenu h = it->second;
    view->menus.erase(it);
    if (command < 0) {
        h.args->put_Handled(FALSE);
    } else {
        // Command 0 is no command: the menu closes and nothing runs.
        h.args->put_SelectedCommandId(static_cast<UINT32>(command));
        h.args->put_Handled(TRUE);
    }
    h.deferral->Complete();
    return S_OK;
}

int32_t wv_view_ask_leave(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    view->probing = true;
    HRESULT hr = view->web->Navigate(L"about:blank");
    if (FAILED(hr)) view->probing = false;
    return hr;
}

int32_t wv_view_stop_ask(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    view->probing = false;
    return S_OK;
}

int32_t wv_view_kept(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    view->kept = true;
    return S_OK;
}

int32_t wv_view_request_favicon(wv_view* view, int32_t size) {
    if (!usable(view) || size < 1 || size > 128) return E_INVALIDARG;
    ComPtr<ICoreWebView2_15> web15;
    HRESULT hr = view->web.As(&web15);
    if (FAILED(hr)) return hr;
    int32_t seq = ++view->favicon_seq;
    std::shared_ptr<bool> alive = view->alive;
    // A page without an icon gets the browser's stand-in image from GetFavicon: its
    // address is empty, and that is no icon.
    LPWSTR uri = nullptr;
    bool has_icon = SUCCEEDED(web15->get_FaviconUri(&uri)) && uri && uri[0];
    CoTaskMemFree(uri);
    if (!has_icon) {
        bool posted = post([view, seq, alive] {
            if (!*alive || view->closing || seq != view->favicon_seq) return;
            view->favicon_size = 0;
            send(view, WV_EVENT_FAVICON_READY, 0, nullptr);
        });
        return posted ? S_OK : E_FAIL;
    }
    return web15->GetFavicon(
        COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG,
        Callback<ICoreWebView2GetFaviconCompletedHandler>(
            [view, seq, size, alive](HRESULT result, IStream* stream) -> HRESULT {
                // Only posted from here; the stream is read and decoded from the message loop.
                ComPtr<IStream> keep(stream);
                post([view, seq, size, alive, result, keep] {
                    if (!*alive || view->closing || seq != view->favicon_seq) return;
                    int32_t answer = FAILED(result) ? -1 : decode_favicon(keep.Get(), size, view->favicon_pixels);
                    view->favicon_size = answer > 0 ? answer : 0;
                    send(view, WV_EVENT_FAVICON_READY, answer, nullptr);
                });
                return S_OK;
            }).Get());
}

// Adds the bytes of base64 text to out; false when it is not base64 or out would hold more than FAVICON_MAX_BYTES.
static bool add_base64(const std::string& text, std::vector<BYTE>& out) {
    uint32_t bits = 0;
    int held = 0;
    for (char c : text) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') break;
        else return false;
        bits = (bits << 6) | static_cast<uint32_t>(v);
        held += 6;
        if (held >= 8) {
            held -= 8;
            if (out.size() >= FAVICON_MAX_BYTES) return false;
            out.push_back(static_cast<BYTE>((bits >> held) & 0xFF));
        }
    }
    return true;
}

// Adds the text of the answer's "data" to out as UTF-8; false when it is cut off, or out would hold too much.
static bool add_json_text(const std::string& json, std::vector<BYTE>& out) {
    size_t at = json.find("\"data\":\"");
    if (at == std::string::npos) return false;
    std::wstring text;
    auto put = [&](const std::string& part) {
        out.insert(out.end(), part.begin(), part.end());
    };
    auto put_units = [&] {
        if (!text.empty()) put(to_utf8(text.c_str()));
        text.clear();
    };
    for (at += 8; at < json.size() && out.size() < FAVICON_MAX_BYTES; at++) {
        char c = json[at];
        if (c == '"') {
            put_units();
            return true;
        }
        if (c != '\\') {
            put_units();
            out.push_back(static_cast<BYTE>(c));
            continue;
        }
        if (++at >= json.size()) return false;
        c = json[at];
        if (c == 'u') {
            if (at + 4 >= json.size()) return false;
            wchar_t unit = static_cast<wchar_t>(strtoul(json.substr(at + 1, 4).c_str(), nullptr, 16));
            // Two halves of one character are put together before they are written; a zero would end the text.
            if (unit) text += unit;
            at += 4;
            continue;
        }
        put_units();
        const char* plain = strchr("n\nr\rt\tb\bf\f", c);
        out.push_back(static_cast<BYTE>(plain && c ? plain[1] : c));
    }
    return false;
}

// Calls a DevTools method of the page for the icon being loaded and gives its answer ("" when it failed) to next,
// unless the view is gone or another icon was asked for since. No domain is turned on, so the page sees nothing.
static HRESULT icon_call(wv_view* v, int32_t seq, const wchar_t* method, const std::wstring& params,
                         std::function<void(const std::string&)> next) {
    std::shared_ptr<bool> alive = v->alive;
    return v->web->CallDevToolsProtocolMethod(method, params.c_str(),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [v, seq, alive, next](HRESULT hr, LPCWSTR result) -> HRESULT {
                if (!*alive || v->closing || v->dead || !v->web || seq != v->site_icon_seq) return S_OK;
                next(SUCCEEDED(hr) && result ? to_utf8(result) : std::string());
                return S_OK;
            }).Get());
}

static void icon_loaded(wv_view* v, int32_t answer) {
    v->site_icon_size = answer > 0 ? answer : 0;
    send_later(v, WV_EVENT_SITE_ICON, answer);
}

// Whether a file is an SVG: text whose first element, after what may stand before it, is svg.
static bool svg_file(const std::vector<BYTE>& bytes) {
    std::string head(bytes.begin(), bytes.begin() + std::min<size_t>(bytes.size(), 4096));
    size_t at = head.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
    for (;;) {
        at = head.find_first_not_of(" \t\r\n", at);
        if (at == std::string::npos || head[at] != '<') return false;
        if (head.compare(at, 4, "<svg") == 0) return true;
        const char* end = head.compare(at, 4, "<!--") == 0 ? "-->" : head.compare(at, 2, "<?") == 0 ? "?>" : head.compare(at, 9, "<!DOCTYPE") == 0 ? ">" : nullptr;
        if (!end) return false;
        at = head.find(end, at);
        if (at == std::string::npos) return false;
        at += strlen(end);
    }
}

static std::wstring base64_text(const std::vector<BYTE>& bytes) {
    static const wchar_t* digits = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::wstring out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        uint32_t n = bytes[i] << 16 | (i + 1 < bytes.size() ? bytes[i + 1] << 8 : 0) | (i + 2 < bytes.size() ? bytes[i + 2] : 0);
        out += digits[n >> 18];
        out += digits[(n >> 12) & 63];
        out += i + 1 < bytes.size() ? digits[(n >> 6) & 63] : L'=';
        out += i + 2 < bytes.size() ? digits[n & 63] : L'=';
    }
    return out;
}

// Has the engine draw an SVG icon as size x size pixels, in the sandbox of the page it belongs to and in a world of its
// own, where the page's script sees nothing of it. As a picture the SVG runs no script and loads nothing.
static void icon_draw_svg(wv_view* v, int32_t seq, int32_t size, const std::wstring& frame, const std::vector<BYTE>& bytes) {
    std::wstring n = std::to_wstring(size);
    std::wstring code = L"(async () => { const i = new Image(); i.src = 'data:image/svg+xml;base64," + base64_text(bytes) +
        L"'; await i.decode(); const c = document.createElement('canvas'); c.width = c.height = " + n +
        L"; const w = i.naturalWidth || 1, h = i.naturalHeight || 1, k = " + n + L" / Math.max(w, h);"
        L" c.getContext('2d').drawImage(i, (" + n + L" - w * k) / 2, (" + n + L" - h * k) / 2, w * k, h * k);"
        L" return c.toDataURL('image/png'); })()";
    HRESULT hr = icon_call(v, seq, L"Page.createIsolatedWorld", L"{\"frameId\":" + frame + L",\"worldName\":\"goodnet icon\"}",
        [v, seq, size, code](const std::string& made) {
            std::string world = devtools_field(made, "\"executionContextId\":");
            std::wstring params = L"{\"expression\":\"" + code + L"\",\"contextId\":" + std::wstring(world.begin(), world.end()) +
                L",\"awaitPromise\":true,\"returnByValue\":true}";
            HRESULT hr = world.empty() ? E_FAIL : icon_call(v, seq, L"Runtime.evaluate", params, [v, size](const std::string& json) {
                std::vector<BYTE> png;
                ComPtr<IStream> stream;
                // The text of a data address has a comma, so what follows it is asked for.
                if (add_base64(devtools_field(json, "\"data:image/png;base64,"), png) && !png.empty()) {
                    stream.Attach(SHCreateMemStream(png.data(), static_cast<UINT>(png.size())));
                }
                icon_loaded(v, stream ? decode_favicon(stream.Get(), size, v->site_icon_pixels) : -1);
            });
            if (FAILED(hr)) icon_loaded(v, -1);
        });
    if (FAILED(hr)) icon_loaded(v, -1);
}

// Reads the next piece of the loaded file; at its end closes it and decodes what was read.
static void icon_read(wv_view* v, int32_t seq, int32_t size, const std::wstring& frame, const std::wstring& handle, std::shared_ptr<std::vector<BYTE>> bytes) {
    std::wstring params = L"{\"handle\":" + handle + L"}";
    HRESULT hr = icon_call(v, seq, L"IO.read", params, [v, seq, size, frame, handle, params, bytes](const std::string& json) {
        // A file of text comes as it is, with JSON's escapes, unless the engine was not sure of its bytes.
        std::string data = devtools_field(json, "\"data\":\"");
        bool ok = json.find("\"base64Encoded\":true") != std::string::npos ? add_base64(data, *bytes) : add_json_text(json, *bytes);
        bool more = ok && json.find("\"eof\":true") == std::string::npos;
        if (more) {
            icon_read(v, seq, size, frame, handle, bytes);
            return;
        }
        icon_call(v, seq, L"IO.close", params, [](const std::string&) {});
        if (ok && bytes->size() <= SVG_MAX_BYTES && svg_file(*bytes)) {
            icon_draw_svg(v, seq, size, frame, *bytes);
            return;
        }
        ComPtr<IStream> stream;
        if (ok && !bytes->empty()) stream.Attach(SHCreateMemStream(bytes->data(), static_cast<UINT>(bytes->size())));
        icon_loaded(v, stream ? decode_favicon(stream.Get(), size, v->site_icon_pixels, SITE_ICON_MAX_SIDE) : -1);
    });
    if (FAILED(hr)) icon_loaded(v, -1);
}

int32_t wv_view_load_icon(wv_view* view, const uint16_t* url, int32_t size) {
    if (!usable(view) || !url || size < 1 || size > 128) return E_INVALIDARG;
    std::wstring address = wc(url);
    if (address.size() > 2048 || (address.rfind(L"https://", 0) != 0 && address.rfind(L"http://", 0) != 0)) return E_INVALIDARG;
    int32_t seq = ++view->site_icon_seq;
    wv_view* v = view;
    return icon_call(v, seq, L"Page.getFrameTree", L"{}", [v, seq, size, address](const std::string& tree) {
        size_t at = tree.find("\"frame\":{");
        std::string id = at == std::string::npos ? "" : devtools_field(tree.substr(at), "\"id\":\"");
        std::wstring frame = json_text(std::wstring(id.begin(), id.end()));
        std::wstring params = L"{\"frameId\":" + frame + L",\"url\":" + json_text(address) +
            L",\"options\":{\"disableCache\":false,\"includeCredentials\":false}}";
        HRESULT hr = id.empty() ? E_FAIL : icon_call(v, seq, L"Network.loadNetworkResource", params, [v, seq, size, frame](const std::string& json) {
            std::string handle = devtools_field(json, "\"stream\":\"");
            if (json.find("\"success\":true") == std::string::npos || handle.empty()) {
                icon_loaded(v, -1);
                return;
            }
            icon_read(v, seq, size, frame, json_text(std::wstring(handle.begin(), handle.end())), std::make_shared<std::vector<BYTE>>());
        });
        if (FAILED(hr)) icon_loaded(v, -1);
    });
}

int32_t wv_view_site_icon_pixels(wv_view* view, uint32_t* out, int32_t capacity) {
    if (!view || !out || capacity < 0) return E_INVALIDARG;
    int32_t n = view->site_icon_size * view->site_icon_size;
    if (n > capacity || static_cast<size_t>(n) > view->site_icon_pixels.size()) return E_INVALIDARG;
    if (n > 0) memcpy(out, view->site_icon_pixels.data(), static_cast<size_t>(n) * sizeof(uint32_t));
    return n;
}

// Sets COM up on the calling thread for as long as the scope lasts, when it is not set up there yet, so the
// image functions run on any thread (the import's worker as well as the message loop's).
class ComScope {
public:
    ComScope() : owned_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
    ~ComScope() {
        if (owned_) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    bool owned_;
};

// The value of one hex digit, or -1.
int icon_hex_digit(uint16_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int32_t wv_icon_decode_hex(const uint16_t* hex, int32_t units, int32_t size, uint32_t* out, int32_t capacity) {
    if (!hex || units < 0 || (units & 1) || size < 1 || size > 128 || !out || capacity < size * size) return E_INVALIDARG;
    if (static_cast<size_t>(units) / 2 > FAVICON_MAX_BYTES) return -1;
    std::vector<BYTE> bytes(static_cast<size_t>(units) / 2);
    for (size_t i = 0; i < bytes.size(); i++) {
        int hi = icon_hex_digit(hex[2 * i]);
        int lo = icon_hex_digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        bytes[i] = static_cast<BYTE>(hi * 16 + lo);
    }
    if (bytes.empty()) return 0;
    ComScope com;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
    if (!stream) return E_OUTOFMEMORY;
    std::vector<uint32_t> pixels;
    int32_t answer = decode_favicon(stream.Get(), size, pixels);
    if (answer > 0) memcpy(out, pixels.data(), pixels.size() * sizeof(uint32_t));
    return answer;
}

int32_t wv_test_decode_favicon(const uint8_t* data, int32_t length, int32_t size, uint32_t* out, int32_t capacity) {
    if (!data || length < 0 || size < 1 || size > 128 || !out || capacity < size * size) return E_INVALIDARG;
    HRESULT hr = thread_setup();
    if (FAILED(hr)) return hr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(data, static_cast<UINT>(length)));
    if (!stream) return E_OUTOFMEMORY;
    std::vector<uint32_t> pixels;
    int32_t answer = decode_favicon(stream.Get(), size, pixels);
    if (answer > 0) memcpy(out, pixels.data(), pixels.size() * sizeof(uint32_t));
    return answer;
}

int32_t wv_view_favicon_pixels(wv_view* view, uint32_t* out, int32_t capacity) {
    if (!view || !out || capacity < 0) return E_INVALIDARG;
    int32_t n = view->favicon_size * view->favicon_size;
    if (n > capacity || static_cast<size_t>(n) > view->favicon_pixels.size()) return E_INVALIDARG;
    if (n > 0) memcpy(out, view->favicon_pixels.data(), static_cast<size_t>(n) * sizeof(uint32_t));
    return n;
}

int32_t wv_app_icon(const uint16_t* app_id, int32_t size, uint32_t* out, int32_t capacity) {
    if (!app_id || !out || size < 16 || size > 256 || capacity < size * size) return E_INVALIDARG;
    ComScope com;
    std::wstring name = L"shell:AppsFolder\\" + std::wstring(wc(app_id));
    ComPtr<IShellItemImageFactory> factory;
    HRESULT hr = SHCreateItemFromParsingName(name.c_str(), nullptr, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;
    HBITMAP bitmap = nullptr;
    SIZE want{size, size};
    hr = factory->GetImage(want, SIIGBF_ICONONLY, &bitmap);
    if (FAILED(hr) || !bitmap) return FAILED(hr) ? hr : E_FAIL;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    BITMAP made{};
    bool fits = GetObjectW(bitmap, sizeof made, &made) && made.bmWidth == size && made.bmHeight == size;
    HDC screen = GetDC(nullptr);
    int lines = fits ? GetDIBits(screen, bitmap, 0, static_cast<UINT>(size), out, &info, DIB_RGB_COLORS) : 0;
    ReleaseDC(nullptr, screen);
    DeleteObject(bitmap);
    return lines == size ? size : E_FAIL;
}

int32_t wv_image_write(const uint16_t* path, const uint32_t* pixels, int32_t w, int32_t h, int32_t format) {
    if (!path || w < 1 || h < 1 || (format != 0 && format != 1)) return E_INVALIDARG;
    ComScope com;
    HRESULT hr = write_image_file(reinterpret_cast<const wchar_t*>(path), pixels, static_cast<UINT>(w), static_cast<UINT>(h), format);
    return SUCCEEDED(hr) ? 0 : hr;
}

int32_t wv_image_read(const uint16_t* path, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h) {
    if (!path || !out || !w || !h || capacity < 1) return -1;
    ComScope com;
    std::vector<uint32_t> pixels;
    UINT pw = 0, ph = 0;
    if (!read_image_file(reinterpret_cast<const wchar_t*>(path), pixels, pw, ph, static_cast<size_t>(capacity))) return -1;
    memcpy(out, pixels.data(), pixels.size() * sizeof(uint32_t));
    *w = static_cast<int32_t>(pw);
    *h = static_cast<int32_t>(ph);
    return static_cast<int32_t>(pixels.size());
}

uint32_t wv_view_browser_pid(wv_view* view) {
    UINT32 pid = 0;
    if (!usable(view) || FAILED(view->web->get_BrowserProcessId(&pid))) return 0;
    return pid;
}

int32_t wv_view_devtools(wv_view* view, const uint16_t* method, const uint16_t* params_json) {
    if (!usable(view) || !method || !params_json) return E_INVALIDARG;
    return view->web->CallDevToolsProtocolMethod(wc(method), wc(params_json),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());
}

// The page's own list of places from the engine's answer: its current index, then one
// address per line, each cut to 8192 characters; an address over that is posted as an
// empty line, not cut. An answer that cannot be read is "".
static void history_text(const std::wstring& json, std::wstring& out) {
    size_t at = json.find(L"\"currentIndex\":");
    size_t list = json.find(L"\"entries\":[");
    if (at == std::wstring::npos || list == std::wstring::npos) return;
    out = std::to_wstring(_wtoi(json.c_str() + at + 15));
    const std::wstring key = L"\"url\":\"";
    size_t i = json.find(key, list);
    while (i != std::wstring::npos) {
        std::wstring url;
        bool over = false;
        size_t j = i + key.size();
        for (; j < json.size() && json[j] != L'"'; j++) {
            wchar_t ch = json[j];
            if (ch == L'\\' && j + 1 < json.size()) {
                ch = json[++j];
                if (ch == L'n') ch = L' ';
                else if (ch == L'u' && j + 4 < json.size()) {
                    ch = static_cast<wchar_t>(wcstoul(json.substr(j + 1, 4).c_str(), nullptr, 16));
                    j += 4;
                }
            }
            if (url.size() < 8192) url += ch;
            else over = true;
        }
        out += L'\n';
        if (!over) out += url;
        i = json.find(key, j);
    }
}

int32_t wv_history_read(wv_view* view, int32_t id) {
    if (!usable(view)) return E_INVALIDARG;
    wv_view* v = view;
    std::shared_ptr<bool> alive = view->alive;
    auto open = std::make_shared<bool>(true);
    auto timer = std::make_shared<UINT_PTR>(0);
    HRESULT hr = view->web->CallDevToolsProtocolMethod(L"Page.getNavigationHistory", L"{}",
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [v, id, alive, open, timer](HRESULT hr, LPCWSTR result) -> HRESULT {
                if (!*alive || !*open) return S_OK;
                *open = false;
                kill_timer(*timer);
                std::wstring text;
                if (SUCCEEDED(hr) && result) history_text(result, text);
                send_later_text(v, WV_EVENT_HIST_LIST, id, text.c_str());
                return S_OK;
            }).Get());
    if (FAILED(hr)) return hr;
    // An answer that never comes is told as one the engine could not give.
    *timer = set_timer(3000, [v, id, alive, open, timer] {
        if (!*alive || !*open) return;
        *open = false;
        *timer = 0;
        send_later_text(v, WV_EVENT_HIST_LIST, id, L"");
    });
    return S_OK;
}

int32_t wv_view_set_agent_rules(wv_view* view, int32_t flags) {
    if (!usable(view)) return E_INVALIDARG;
    view->agent_filter = (flags & 1) != 0;
    view->agent_local = (flags & 2) != 0;
    return S_OK;
}

int32_t wv_env_agent_local(wv_env* env, int32_t on) {
    if (!env || !env->net) return E_INVALIDARG;
    agent_net_allow_local(env->net->net, on != 0);
    return S_OK;
}

int32_t wv_downloads_set_handler(wv_download_fn fn, void* user) {
    download_fn = fn;
    download_user = user;
    return S_OK;
}

int32_t wv_downloads_set_ask(wv_ask_fn fn, void* user) {
    download_ask_fn = fn;
    download_ask_user = user;
    return S_OK;
}

int32_t wv_downloads_asking(int32_t on) {
    download_asking = on != 0;
    return S_OK;
}

int32_t wv_download_answer(int32_t id, const uint16_t* path) {
    if (download_asks.find(id) == download_asks.end()) return E_INVALIDARG;
    std::wstring chosen = path ? std::wstring(wc(path)) : std::wstring();
    answer_ask(id, path ? &chosen : nullptr);
    return S_OK;
}

int64_t wv_view_token(wv_view* view) {
    return view ? static_cast<int64_t>(reinterpret_cast<uintptr_t>(view)) : 0;
}

int32_t wv_downloads_set_folder(const uint16_t* dir) {
    download_folder_set = dir ? std::wstring(wc(dir)) : std::wstring();
    return S_OK;
}

int32_t wv_download_control(int32_t handle, int32_t action) {
    auto it = downloads_live.find(handle);
    if (it == downloads_live.end() || action < 0 || action > 2) return E_INVALIDARG;
    auto d = it->second;
    if (!d->op) return E_INVALIDARG;
    // The whole file waits for its name only: there is nothing to pause, and a cancel leaves it as it is.
    if (d->whole_at) {
        if (action == 2) dl_name(d, true);
        return action == 2 ? S_OK : E_INVALIDARG;
    }
    if (action == 0) {
        HRESULT hr = d->op->Pause();
        if (d->blind && SUCCEEDED(hr)) {
            d->blind_paused = true;
            dl_update(d);
        }
        return hr;
    }
    if (action == 1) {
        COREWEBVIEW2_DOWNLOAD_STATE s = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
        d->op->get_State(&s);
        d->same_op = s == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED && d->state == DL_INTERRUPTED;
        HRESULT hr = d->op->Resume();
        if (FAILED(hr)) {
            d->same_op = false;
            return hr;
        }
        if (d->broken || d->blind_paused) {
            d->broken = d->blind_paused = false;
            dl_update(d);
        }
        return hr;
    }
    // The engine has nothing going on for an interrupted download, takes no cancel of it and says
    // nothing about it again (its folder or its drive may be gone): the row ends here.
    bool stuck = d->state == DL_INTERRUPTED || dl_cut_off(d->op.Get());
    HRESULT hr = d->op->Cancel();
    if (!stuck || d->ended) return hr;
    dl_drop_part(*d);
    dl_set_live(d, false);
    d->state = DL_CANCELLED;
    dl_end(d);
    return S_OK;
}

int32_t wv_download_settle(const uint16_t* path, int64_t start_ms, uint16_t* out, int32_t capacity) {
    if (!path || !out || capacity <= 0) return E_INVALIDARG;
    DlRec d;
    d.path = wc(path);
    if (!drive_path(d.path)) return 0;
    d.part = part_name(d.path);
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (d.part.empty() || name_awaited(d.part) || !regular_file(d.part) || !GetFileAttributesExW(d.part.c_str(), GetFileExInfoStandard, &a)) return 0;
    // One made long after the download began is another browser's, which uses the same ending.
    ULARGE_INTEGER made;
    made.LowPart = a.ftCreationTime.dwLowDateTime;
    made.HighPart = a.ftCreationTime.dwHighDateTime;
    int64_t late = static_cast<int64_t>((made.QuadPart - 116444736000000000ULL) / 10000ULL) - start_ms;
    if (late > 120000 || late < -86400000 || !file_free(d.part)) return 0;
    // The engine marks a file once it has all of it. One it had still to check is not taken for good.
    std::string mark;
    if (risky_name(d.path) || !read_mark(d.part, mark) || !mark_zone3(mark)) return DeleteFileW(d.part.c_str()) ? 1 : 0;
    dl_take_name(d, true);
    if (d.kept || d.path.size() + 1 > static_cast<size_t>(capacity)) return 0;
    memcpy(out, d.path.c_str(), (d.path.size() + 1) * sizeof(wchar_t));
    return 2;
}

int32_t wv_download_review(int32_t handle) {
    auto it = downloads_live.find(handle);
    if (it == downloads_live.end()) return E_INVALIDARG;
    auto d = it->second;
    // The window opens on a view of the same profile that the user can see, never on a hidden
    // or parked one or a popup that closed. With none it opens as soon as one is.
    if (dl_open_review(d)) {
        d->review_wanted = false;
        return S_OK;
    }
    d->review_wanted = true;
    return S_OK;
}

// Whether the text is an http or https address, which is all a retry takes (a data: or blob:
// address belongs to the page that made it and cannot be fetched again).
bool web_address(const std::wstring& u) {
    if (u.empty() || u.size() > 8192) return false;
    for (wchar_t c : u) {
        if (c < 32) return false;
    }
    return _wcsnicmp(u.c_str(), L"http://", 7) == 0 || _wcsnicmp(u.c_str(), L"https://", 8) == 0;
}

int32_t wv_downloads_retry(wv_env* env, const uint16_t* url, const uint16_t* referrer) {
    if (!env || !url || env->priv || env->agent) return E_INVALIDARG;
    std::wstring target = wc(url);
    if (!web_address(target)) return E_INVALIDARG;
    // The page the file came from goes along as the referrer, when it is a web page too.
    std::wstring from = referrer ? std::wstring(wc(referrer)) : std::wstring();
    if (!web_address(from)) from.clear();
    auto hold = env->hold;
    hold->for_stay = false;
    hold->env = env->env;
    hold->alive = env->alive;
    auto go = [hold, target, from] {
        ComPtr<ICoreWebView2> web;
        if (!hold->controller || FAILED(hold->controller->get_CoreWebView2(&web))) return;
        bool sent = false;
        ComPtr<ICoreWebView2_2> web2;
        ComPtr<ICoreWebView2Environment2> env2;
        if (!from.empty() && SUCCEEDED(web.As(&web2)) && SUCCEEDED(hold->env.As(&env2))) {
            ComPtr<ICoreWebView2WebResourceRequest> request;
            std::wstring header = L"Referer: " + from;
            sent = SUCCEEDED(env2->CreateWebResourceRequest(target.c_str(), L"GET", nullptr, header.c_str(), &request)) &&
                   SUCCEEDED(web2->NavigateWithWebResourceRequest(request.Get()));
        }
        if (!sent) web->Navigate(target.c_str());
        // A page that was no download is not kept in the hidden view. Each retry has its own
        // timer, which only blanks the page that retry made.
        uint32_t gen = ++hold->nav_gen;
        std::weak_ptr<ProfileHold> w = hold;
        set_timer(10000, [w, gen] {
            auto h = w.lock();
            ComPtr<ICoreWebView2> page;
            if (h && h->nav_gen == gen && h->controller && SUCCEEDED(h->controller->get_CoreWebView2(&page))) page->Navigate(L"about:blank");
        });
    };
    if (hold->controller) {
        go();
        return S_OK;
    }
    hold->waiting.push_back([go](bool have) {
        if (have) go();
    });
    make_hidden(hold);
    return S_OK;
}

// Opens a file as a double click does, and returns once it is on its way: the shell's Security
// Warning waits for an answer, which must not hold up the window. Only a file that is there as
// a plain file on a drive, whose own mark says internet zone (a file with no mark is never
// opened from here), and of a risky type only when the user chose to run it anyway.
int32_t wv_open_file(const uint16_t* path, int32_t anyway) {
    if (!path) return E_INVALIDARG;
    std::wstring file = wc(path);
    if (!drive_path(file) || !regular_file(file)) return E_INVALIDARG;
    std::string mark;
    if (!read_mark(file, mark) || !mark_zone3(mark)) return E_ACCESSDENIED;
    if (!anyway && risky_name(file)) return E_ACCESSDENIED;
    try {
        std::thread([file] {
            // No CoUninitialize: it takes the shell's DLLs out of memory while the shell's own threads may still
            // read in them, and the process dies of a memory fault (see file_picker.iyi). What stays is small.
            (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof info;
            info.fMask = SEE_MASK_NOASYNC;
            info.lpVerb = L"open";
            info.lpFile = file.c_str();
            info.nShow = SW_SHOWNORMAL;
            ShellExecuteExW(&info);
        }).detach();
    } catch (...) {
        return E_FAIL;
    }
    return S_OK;
}

int32_t wv_show_in_folder(const uint16_t* path) {
    if (!path) return E_INVALIDARG;
    std::wstring file = wc(path);
    if (!drive_path(file) || !regular_file(file)) return E_INVALIDARG;
    PIDLIST_ABSOLUTE pidl = nullptr;
    HRESULT hr = SHParseDisplayName(file.c_str(), nullptr, &pidl, 0, nullptr);
    if (FAILED(hr) || !pidl) return FAILED(hr) ? hr : E_FAIL;
    hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    CoTaskMemFree(pidl);
    return hr;
}

int32_t wv_download_risky_type(const uint16_t* name) {
    return name && risky_name(wc(name)) ? 1 : 0;
}

// The risky types as one text, separated by spaces: its length in units, or the room needed
// (negated) when capacity is too small.
int32_t wv_download_risky_types(uint16_t* out, int32_t capacity) {
    std::wstring all;
    for (auto t : RISKY_TYPES) {
        if (!all.empty()) all += L' ';
        all += t;
    }
    int32_t n = static_cast<int32_t>(all.size());
    if (!out || capacity < n + 1) return -(n + 1);
    memcpy(out, all.c_str(), (all.size() + 1) * sizeof(wchar_t));
    return n;
}

#ifdef WVSHIM_TEST
int32_t wv_test_read_mark(const uint16_t* path, uint16_t* out, int32_t capacity) {
    if (!path || !out || capacity <= 0) return E_INVALIDARG;
    std::string text;
    if (!read_mark(wc(path), text)) return -1;
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (n < 0 || n + 1 > capacity) return E_FAIL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), reinterpret_cast<wchar_t*>(out), n);
    out[n] = 0;
    return n;
}

int32_t wv_view_test_download_dialog(wv_view* view) {
    if (!view || !view->web) return -1;
    ComPtr<ICoreWebView2_9> web9;
    BOOL open = FALSE;
    if (FAILED(view->web.As(&web9)) || FAILED(web9->get_IsDefaultDownloadDialogOpen(&open))) return -1;
    return open ? 1 : 0;
}

int32_t wv_test_downloads_live(void) {
    return static_cast<int32_t>(downloads_live.size());
}

int32_t wv_test_downloads_parked(void) {
    return static_cast<int32_t>(parked_views.size());
}
#endif

int32_t wv_downloads_folder(uint16_t* out, int32_t capacity) {
    if (!out || capacity <= 0) return E_INVALIDARG;
    PWSTR path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, &path);
    if (FAILED(hr) || !path) {
        CoTaskMemFree(path);
        return FAILED(hr) ? hr : E_FAIL;
    }
    size_t n = wcslen(path);
    if (n + 1 > static_cast<size_t>(capacity)) {
        CoTaskMemFree(path);
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    memcpy(out, path, (n + 1) * sizeof(wchar_t));
    CoTaskMemFree(path);
    return static_cast<int32_t>(n);
}

int32_t wv_folder_state(const uint16_t* dir) {
    if (!dir) return E_INVALIDARG;
    std::wstring path = wc(dir);
    if (PathIsNetworkPathW(path.c_str())) return 0;
    DWORD a = GetFileAttributesW(path.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    std::wstring root = path.substr(0, 3);
    return GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES ? 2 : 1;
}

int32_t wv_folder_check(const uint16_t* dir) {
    if (!dir) return E_INVALIDARG;
    std::wstring path = wc(dir);
    // First, as Windows says that a folder this deep is not there.
    if (name_room(path) == 0) return 3;
    DWORD a = GetFileAttributesW(path.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    HANDLE h = CreateFileW(path.c_str(), FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return 0;
    }
    // Any other failure is a file system that does not take the question, which says nothing of its files.
    DWORD e = GetLastError();
    return e == ERROR_ACCESS_DENIED || e == ERROR_WRITE_PROTECT ? 2 : 0;
}

int32_t wv_pick_folder(void* owner, const uint16_t* title, const uint16_t* start, uint32_t options, uint16_t* out, int32_t capacity) {
    if (!title || !start || !out || capacity <= 0) return E_INVALIDARG;
    ComPtr<IFileOpenDialog> dialog;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr)) return hr;
    FILEOPENDIALOGOPTIONS has = 0;
    if (FAILED(hr = dialog->GetOptions(&has)) || FAILED(hr = dialog->SetOptions(has | options))) return hr;
    dialog->SetTitle(wc(title));
    ComPtr<IShellItem> from;
    if (!*start || FAILED(SHCreateItemFromParsingName(wc(start), nullptr, IID_PPV_ARGS(&from)))) {
        SHGetKnownFolderItem(FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&from));
    }
    if (from) dialog->SetFolder(from.Get());
    hr = dialog->Show(static_cast<HWND>(owner));
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return 0;
    if (FAILED(hr)) return hr;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(hr = dialog->GetResult(&item)) || FAILED(hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return hr;
    size_t n = wcslen(path);
    bool fits = n + 1 <= static_cast<size_t>(capacity);
    if (fits) memcpy(out, path, (n + 1) * sizeof(wchar_t));
    CoTaskMemFree(path);
    return fits ? static_cast<int32_t>(n) : HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
}

int32_t wv_test_plain_file_name(const uint16_t* name, uint16_t* out, int32_t capacity) {
    if (!name || !out || capacity <= 0) return E_INVALIDARG;
    std::wstring plain = plain_file_name(wc(name));
    if (plain.size() + 1 > static_cast<size_t>(capacity)) return E_FAIL;
    memcpy(out, plain.c_str(), (plain.size() + 1) * sizeof(wchar_t));
    return static_cast<int32_t>(plain.size());
}

int32_t wv_agent_url_allowed(const uint16_t* url, int32_t allow_local) {
    if (!url) return 0;
    return agent_url_ok(wc(url), allow_local != 0, false) ? 1 : 0;
}

#ifdef WVSHIM_TEST
int32_t wv_test_content_answer(const uint16_t* url, int32_t trusted, int32_t* status, uint16_t* headers, int32_t capacity, int32_t* body_length) {
    if (!url || !status || !body_length || capacity < 0) return E_INVALIDARG;
    ContentReply reply = content_reply(wc(url), trusted != 0);
    std::wstring text = content_headers(reply);
    *status = reply.status;
    *body_length = static_cast<int32_t>(reply.size);
    if (headers) {
        if (static_cast<size_t>(capacity) <= text.size()) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        memcpy(headers, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
    }
    return static_cast<int32_t>(text.size());
}

int32_t wv_view_test_content(wv_view* view, int32_t which) {
    if (!view || view->closing) return -1;
    return which == 0 ? view->content_served : view->content_refused;
}
#endif

int32_t wv_view_allow_internal(wv_view* view, const uint16_t* url) {
    if (!usable(view) || !url) return E_INVALIDARG;
    view->internal_allow = wc(url);
    return S_OK;
}

int32_t wv_view_allow_extension(wv_view* view, const uint16_t* url) {
    if (!usable(view) || !url || !extension_address(reinterpret_cast<const wchar_t*>(url))) return E_INVALIDARG;
    view->extension_allow = wc(url);
    return S_OK;
}

int32_t wv_view_set_popup_filter(wv_view* view, const uint16_t* url) {
    if (!usable(view) || !url || !extension_address(reinterpret_cast<const wchar_t*>(url))) return E_INVALIDARG;
    // The root is the address up to and including the slash that ends the extension's ID.
    std::wstring full = wc(url);
    size_t end_of_id = full.find(L'/', 19);
    if (end_of_id == std::wstring::npos) return E_INVALIDARG;
    view->popup_prefix = full.substr(0, end_of_id + 1);
    return S_OK;
}

int32_t wv_view_post_json(wv_view* view, const uint16_t* token, const uint16_t* json) {
    if (!usable(view) || !token || !json || !view->goodnet_committed) return E_ACCESSDENIED;
    // The answer goes to the document that sent the message: its token must be the current one.
    std::wstring t = wc(token);
    if (t.empty() || t != view->content_token) return E_ACCESSDENIED;
    if (wcslen(wc(json)) > 262144) return E_INVALIDARG;
    return view->web->PostWebMessageAsJson(wc(json));
}

int32_t wv_devtools_call(wv_view* view, const uint16_t* session, const uint16_t* method, const uint16_t* params_json, int32_t id) {
    if (!usable(view) || !method || !params_json || id <= 0 || view->dev_pending.count(id)) return E_INVALIDARG;
    dev_touch(view);
    auto call = std::make_shared<DevCall>();
    std::shared_ptr<bool> alive = view->alive;
    wv_view* v = view;
    std::wstring name = wc(method);
    // It would take the scripts of the store's button and of hidden parts from the next documents too.
    if (name == L"Page.disable" && !(session && *session) && (view->hide_on || view->store_on)) name = L"Page.enable";
    // goodnet's picture in picture start is a Runtime.evaluate with a user gesture: the page has the
    // activation it makes, so its windows and fullscreen are held back for GESTURE_HOLD_MS.
    if (name == L"Runtime.evaluate" && std::wstring(wc(params_json)).find(L"\"userGesture\":true") != std::wstring::npos) {
        v->gesture_until = GetTickCount64() + GESTURE_HOLD_MS;
    }
    // The page tells of an agent's press as of any other (busy_script, 'g'), but not of Escape.
    std::wstring_view params = wc(params_json);
    auto says = [&params](const wchar_t* s) { return params.find(s) != std::wstring_view::npos; };
    if ((name == L"Input.dispatchMouseEvent" && says(L"\"mousePressed\"")) ||
        (name == L"Input.dispatchKeyEvent" && (says(L"\"rawKeyDown\"") || says(L"\"keyDown\"")) && !says(L"\"key\":\"Escape\""))) {
        if (GetTickCount64() - v->agent_press_at >= AGENT_PRESS_MS) v->agent_presses = 0;
        v->agent_presses++;
        v->agent_press_at = GetTickCount64();
    }
    bool is_tree = name == L"Accessibility.getFullAXTree" || name == L"Accessibility.getPartialAXTree";
    auto handler = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
        [v, id, call, alive, is_tree](HRESULT hr, LPCWSTR result) -> HRESULT {
            if (!*alive || !call->open) return S_OK;
            call->open = false;
            kill_timer(call->timer);
            v->dev_pending.erase(id);
            DevResult r;
            r.hr = hr;
            if (SUCCEEDED(hr)) r.json = to_utf8(result);
            if (SUCCEEDED(hr) && is_tree) {
                LARGE_INTEGER t0, t1, f;
                QueryPerformanceFrequency(&f);
                QueryPerformanceCounter(&t0);
                trim_ax_tree(&r.json);
                QueryPerformanceCounter(&t1);
                v->dev_trim_us = static_cast<int32_t>((t1.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart);
            }
            v->dev_results[id] = std::move(r);
            send_later(v, WV_EVENT_DEVTOOLS_DONE, id);
            return S_OK;
        });
    v->dev_pending[id] = call;
    call->timer = set_timer(static_cast<UINT>(v->dev_timeout_ms < 1 ? 1 : v->dev_timeout_ms), [v, id, call, alive] {
        if (!*alive || !call->open) return;
        call->open = false;
        call->timer = 0;
        v->dev_pending.erase(id);
        DevResult r;
        r.hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        v->dev_results[id] = std::move(r);
        send(v, WV_EVENT_DEVTOOLS_DONE, id, nullptr);
    });
    HRESULT hr;
    if (session && *session) {
        ComPtr<ICoreWebView2_11> web11;
        hr = v->web.As(&web11);
        if (SUCCEEDED(hr)) hr = web11->CallDevToolsProtocolMethodForSession(wc(session), wc(method), wc(params_json), handler.Get());
    } else {
        hr = v->web->CallDevToolsProtocolMethod(name.c_str(), wc(params_json), handler.Get());
    }
    if (FAILED(hr)) {
        call->open = false;
        kill_timer(call->timer);
        v->dev_pending.erase(id);
        return hr;
    }
    return S_OK;
}

int32_t wv_store_watch(wv_view* view) {
    if (!usable(view) || view->agent_filter) return E_INVALIDARG;
    view->store_wanted = true;
    return S_OK;
}

int32_t wv_store_face(wv_view* view, const uint16_t* json) {
    if (!usable(view) || !json || !view->store_wanted) return E_INVALIDARG;
    view->store_face = wc(json);
    store_show(view);
    return S_OK;
}

int32_t wv_view_tell_press(wv_view* view) {
    if (!usable(view)) return E_INVALIDARG;
    view->tell_press = true;
    return S_OK;
}

int32_t wv_devtools_subscribe(wv_view* view, const uint16_t* name) {
    if (!usable(view) || !name || !*name) return E_INVALIDARG;
    dev_touch(view);
    std::shared_ptr<bool> alive = view->alive;
    std::wstring n = wc(name);
    wv_view* v = view;
    return dev_subscribe(v, v->dev_subs, n, [v, alive, n](const std::wstring& session, LPCWSTR json) {
        if (!*alive || v->closing) return;
        int32_t id = --v->dev_event_seq;
        DevResult r;
        r.json = to_utf8(json);
        v->dev_results[id] = std::move(r);
        send_later_text(v, WV_EVENT_DEVTOOLS_EVENT, id, (n + L" " + session).c_str());
    });
}

int32_t wv_devtools_take(wv_view* view, int32_t id, const uint8_t** data, int32_t* length, int32_t* hr) {
    if (!view || !data || !length || !hr) return E_INVALIDARG;
    auto it = view->dev_results.find(id);
    if (it == view->dev_results.end()) return E_INVALIDARG;
    *data = reinterpret_cast<const uint8_t*>(it->second.json.data());
    *length = static_cast<int32_t>(it->second.json.size());
    *hr = it->second.hr;
    return S_OK;
}

void wv_devtools_free(wv_view* view, int32_t id) {
    if (view) view->dev_results.erase(id);
}

int32_t wv_devtools_sessions(wv_view* view, const uint8_t** data, int32_t* length) {
    if (!view || !data || !length) return E_INVALIDARG;
    if (view->dev_sessions_json.empty()) view->dev_sessions_json = "[]";
    *data = reinterpret_cast<const uint8_t*>(view->dev_sessions_json.data());
    *length = static_cast<int32_t>(view->dev_sessions_json.size());
    return S_OK;
}

int32_t wv_devtools_state(wv_view* view) {
    if (!view) return 0;
    return (view->dev_on ? 1 : 0) | (static_cast<int32_t>(view->dev_sessions.size() & 0x7FFF) << 1) |
           (static_cast<int32_t>(view->dev_pending.size() & 0x7FFF) << 16);
}

int32_t wv_devtools_last_trim_us(wv_view* view) { return view ? view->dev_trim_us : 0; }

int32_t wv_devtools_configure(wv_view* view, int32_t timeout_ms, int32_t idle_ms) {
    if (!view) return E_INVALIDARG;
    if (timeout_ms > 0) view->dev_timeout_ms = timeout_ms;
    if (idle_ms > 0) view->dev_idle_ms = idle_ms;
    return S_OK;
}

int32_t wv_view_execute_script(wv_view* view, int32_t id, const uint16_t* script) {
    if (!usable(view) || !script) return E_INVALIDARG;
    std::shared_ptr<bool> alive = view->alive;
    return view->web->ExecuteScript(wc(script),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [view, id, alive](HRESULT hr, LPCWSTR result) -> HRESULT {
                if (*alive) send_later_text(view, WV_EVENT_SCRIPT, id, SUCCEEDED(hr) && result ? result : L"");
                return S_OK;
            }).Get());
}

int32_t wv_view_map_host(wv_view* view, const uint16_t* host, const uint16_t* folder) {
    if (!usable(view) || !host || !folder) return E_INVALIDARG;
    ComPtr<ICoreWebView2_3> web3;
    HRESULT hr = view->web.As(&web3);
    if (FAILED(hr)) return hr;
    return web3->SetVirtualHostNameToFolderMapping(wc(host), wc(folder), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
}

int32_t wv_picture_place(int32_t* out) {
    if (!out || !picture_placed) return 0;
    out[0] = picture_place.left;
    out[1] = picture_place.top;
    out[2] = picture_place.right - picture_place.left;
    out[3] = picture_place.bottom - picture_place.top;
    return 1;
}

void wv_picture_set_place(int32_t x, int32_t y, int32_t w, int32_t h) {
    picture_placed = w > 0 && h > 0;
    picture_place = {x, y, x + w, y + h};
}

void wv_view_close(wv_view* view) {
    if (!view || view->closing) return;
    view->closing = true;
    if (view->dead) {
        view->permissions.clear();
        view->menus.clear();
    } else {
        cancel_permissions(view);
        cancel_menus(view);
    }
    *view->alive = false;
    forget_profile(view);
    pip_close_windows(view);
    pip_reset(view);
    dev_release(view);
    if (!view->dead) stay_on(view);
    if (view->dead) {
        // Only Close works on a view whose browser exited; the handlers go all the same.
        remove_handlers(view);
        view->controller->Close();
    } else if (view->origin && view->origin->live > 0) {
        // A download of the view goes on, and the engine stops it with the view's controller:
        // the view is kept, empty and out of sight, until the download ends.
        remove_handlers(view);
        block_windows(view);
        cancel_dialogs(view);
        park_view(view);
    } else {
        remove_handlers(view);
        block_windows(view);
        close_view(view);
        // Answered after the close; so are the dialogs of frames
        // that ended earlier.
        cancel_dialogs(view);
        for (auto& held : view->orphans) held.deferral->Complete();
        view->orphans.clear();
    }
    all_views.erase(std::remove(all_views.begin(), all_views.end(), view), all_views.end());
    post([view] {
        view->events(view->events_user, WV_EVENT_RELEASED, 0, nullptr);
        delete view;
    });
}

void* wv_frame_create(void* parent_hwnd, uint32_t rgb) {
    if (!parent_hwnd) return nullptr;
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(&__ImageBase);
    WNDCLASSEXW k{};
    k.cbSize = sizeof k;
    k.lpfnWndProc = frame_proc;
    k.hInstance = inst;
    k.lpszClassName = FRAME_CLASS;
    k.cbWndExtra = 2 * sizeof(LONG_PTR);
    k.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&k) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    HWND h = CreateWindowExW(0, FRAME_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                             0, 0, 0, 0, static_cast<HWND>(parent_hwnd), nullptr, inst, nullptr);
    if (h) SetWindowLongPtrW(h, 0, static_cast<LONG_PTR>(colorref(rgb)));
    return h;
}

int32_t wv_frame_place(void* frame, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius) {
    HWND f = static_cast<HWND>(frame);
    if (!f || !IsWindow(f)) return E_INVALIDARG;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    int square = radius < 0 ? 0 : radius & (WV_SQUARE_LEFT | WV_SQUARE_RIGHT);
    radius = radius < 0 ? 0 : radius & 0xFFF;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    if (radius > 0) radius |= square;
    // The position and size are set first, then the region, in one step; the pixels of
    // that one step are all a page can show cut off by the old shape.
    if (!SetWindowPos(f, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE)) return HRESULT_FROM_WIN32(GetLastError());
    LONG_PTR key = (static_cast<LONG_PTR>(w) << 40) | (static_cast<LONG_PTR>(h) << 16) | static_cast<LONG_PTR>(radius + 1);
    if (GetWindowLongPtrW(f, sizeof(LONG_PTR)) == key) return S_OK;
    SetWindowLongPtrW(f, sizeof(LONG_PTR), key);
    return shape_frame(f, w, h, radius) ? S_OK : E_FAIL;
}

int32_t wv_frame_cut(void* frame, int32_t left, int32_t top, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius) {
    HWND f = static_cast<HWND>(frame);
    if (!f || !IsWindow(f)) return E_INVALIDARG;
    FrameCut c;
    c.left = left;
    c.top = top;
    c.x = x;
    c.y = y;
    c.w = w;
    c.h = h;
    c.radius = radius;
    if (c.any()) frame_cuts[f] = c;
    else frame_cuts.erase(f);
    RECT r;
    GetClientRect(f, &r);
    int round = static_cast<int>(GetWindowLongPtrW(f, sizeof(LONG_PTR)) & 0xFFFF) - 1;
    return shape_frame(f, r.right, r.bottom, round < 0 ? 0 : round) ? S_OK : E_FAIL;
}

void wv_frame_set_color(void* frame, uint32_t rgb) {
    HWND f = static_cast<HWND>(frame);
    if (!f || !IsWindow(f)) return;
    SetWindowLongPtrW(f, 0, static_cast<LONG_PTR>(colorref(rgb)));
    InvalidateRect(f, nullptr, TRUE);
}

int32_t wv_frame_pixels(void* frame, uint32_t* out, int32_t capacity, int32_t* width, int32_t* height) {
    HWND f = static_cast<HWND>(frame);
    if (!f || !IsWindow(f) || !width || !height) return E_INVALIDARG;
    RECT r;
    GetClientRect(f, &r);
    int w = *width = r.right, h = *height = r.bottom;
    if (!out) return S_OK;
    if (w <= 0 || h <= 0 || capacity < w * h) return E_INVALIDARG;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bm ? SelectObject(mem, bm) : nullptr;
    bool taken = bm && PrintWindow(f, mem, PW_RENDERFULLCONTENT);
    GdiFlush();
    if (taken) {
        // Only what the frame's region has of it; see-through beside that.
        std::vector<RECT> parts{r};
        HRGN shape = CreateRectRgn(0, 0, 0, 0);
        if (GetWindowRgn(f, shape) != ERROR) {
            std::vector<char> data(GetRegionData(shape, 0, nullptr));
            auto* d = reinterpret_cast<RGNDATA*>(data.data());
            if (GetRegionData(shape, static_cast<DWORD>(data.size()), d)) {
                auto* first = reinterpret_cast<const RECT*>(d->Buffer);
                parts.assign(first, first + d->rdh.nCount);
            }
        }
        DeleteObject(shape);
        std::fill_n(out, static_cast<size_t>(w) * h, 0u);
        const uint32_t* px = static_cast<const uint32_t*>(bits);
        for (RECT p : parts) {
            if (!IntersectRect(&p, &p, &r)) continue;
            for (LONG y = p.top; y < p.bottom; y++) {
                size_t row = static_cast<size_t>(y) * w;
                for (LONG x = p.left; x < p.right; x++) out[row + x] = px[row + x] | 0xFF000000u;
            }
        }
    }
    if (old) SelectObject(mem, old);
    if (bm) DeleteObject(bm);
    DeleteDC(mem);
    return taken ? S_OK : E_FAIL;
}

void wv_frame_show(void* frame, int32_t visible) {
    HWND f = static_cast<HWND>(frame);
    if (!f || !IsWindow(f)) return;
    ShowWindow(f, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
}

void wv_frame_destroy(void* frame) {
    HWND f = static_cast<HWND>(frame);
    if (f && IsWindow(f)) DestroyWindow(f);
}

namespace {
const wchar_t STAGE_CLASS[] = L"GoodnetAgentStage";

LRESULT CALLBACK stage_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, msg, wp, lp);
}
}  // namespace

void* wv_stage_create(int32_t w, int32_t h) {
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(&__ImageBase);
    WNDCLASSEXW k{};
    k.cbSize = sizeof k;
    k.lpfnWndProc = stage_proc;
    k.hInstance = inst;
    k.lpszClassName = STAGE_CLASS;
    if (!RegisterClassExW(&k) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    // Far off every screen, never activated, not in the task bar or Alt+Tab. It is shown (so
    // the engine paints what is in it) without being activated or brought forward.
    HWND s = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, STAGE_CLASS, L"", WS_POPUP | WS_CLIPCHILDREN,
                             -32000, -32000, w, h, nullptr, nullptr, inst, nullptr);
    if (!s) return nullptr;
    ShowWindow(s, SW_SHOWNOACTIVATE);
    return s;
}

void wv_stage_destroy(void* stage) {
    HWND s = static_cast<HWND>(stage);
    if (s && IsWindow(s)) DestroyWindow(s);
}

}  // extern "C"

HRESULT store_thread_setup(HWND* out) {
    HRESULT hr = thread_setup();
    if (FAILED(hr)) return hr;
    *out = poster;
    return S_OK;
}
