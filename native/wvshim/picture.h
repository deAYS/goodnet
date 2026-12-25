// Tells "Back to tab" in the engine's picture in picture window from every other way that window closes. The window is the
// engine's own and WebView2 says nothing of its buttons: Chromium closes the window, asks its host to show the tab, and the
// host drops that. The page is told only that the picture closed, the same for "Back to tab", for Minimize and for its own
// exitPictureInPicture(). What can be seen from outside are the accessibility events of the window: the button that was
// pressed or has the keyboard, then the window being hidden.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>

struct PictureWatch;

// Watches the picture windows of browser process pid on a thread of its own. back runs on that thread each time one of them
// was closed by its "Back to tab" button. Null when the thread could not start.
std::shared_ptr<PictureWatch> picture_watch(DWORD pid, std::function<void()> back);

// Ends the watch without waiting for its thread; back does not run afterwards.
void picture_unwatch(const std::shared_ptr<PictureWatch>& watch);

// Whether the button with this name at this place, in the picture window at this place, is "Back to tab".
bool picture_back_button(const wchar_t* name, const RECT& button, const RECT& window);

// The picture window process pid shows now, null for none.
HWND picture_window(DWORD pid);

// Whether the user moved the picture or changed its size since it was at first. A video of another shape changes the size a
// little by itself.
bool picture_moved(const RECT& first, const RECT& now);

// Where a picture of the size now goes when the user last had one at kept, on a display with this work area: as large in all
// as that one, in its own shape, and as far from the two edges that one was nearest to.
RECT picture_fit(const RECT& kept, SIZE now, const RECT& work);

#ifdef WVSHIM_TEST
// Tests only: a window with this property stands in for the engine's. The property is the child id of the element that is
// its "Back to tab" button.
extern const wchar_t PICTURE_TEST_BUTTON[];
// Tests only: whether Enter counts as down.
extern bool picture_test_enter;
#endif
