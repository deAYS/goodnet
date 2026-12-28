// Tells "Back to tab" in the engine's video picture window from every other way it closes, which WebView2 does not report.
// It watches the accessibility events of that window from outside: the button pressed, then the window hidden.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>

struct PictureWatch;

// Watches the picture windows of browser process pid. back runs on the watch's own thread after each "Back to tab".
// Null when the thread could not start.
std::shared_ptr<PictureWatch> picture_watch(DWORD pid, std::function<void()> back);

// Ends the watch without waiting for its thread. back does not run afterwards.
void picture_unwatch(const std::shared_ptr<PictureWatch>& watch);

// Whether the button with this name and place, in the picture window at window, is "Back to tab".
bool picture_back_button(const wchar_t* name, const RECT& button, const RECT& window);

// The picture window process pid shows now, null for none.
HWND picture_window(DWORD pid);

// Whether the user moved or resized the picture. A video of another shape changes the size a little by itself.
bool picture_moved(const RECT& first, const RECT& now);

// Where a picture of size now goes when the last one was at kept: as large in area, and as far from its two nearest edges.
RECT picture_fit(const RECT& kept, SIZE now, const RECT& work);

#ifdef WVSHIM_TEST
// Tests only: a window with this property stands in for the engine's. Its value is the child id of the "Back to tab" button.
extern const wchar_t PICTURE_TEST_BUTTON[];
// Tests only: whether Enter counts as down.
extern bool picture_test_enter;
#endif
