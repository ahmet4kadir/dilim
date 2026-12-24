// Tells screen readers what is in the window (UI Automation). The interface
// is drawn by the program itself, so Windows cannot know. Nothing here runs
// until a screen reader or another assistive program asks for the first time.
#pragma once
#include <memory>

#include "ui.h"

namespace dilim {

class Accessible {
public:
    struct Shared;
    // `act` presses an element, `write` sets a text field. Both are called on
    // the window's thread, but in the middle of a request: they should only
    // post a message.
    Accessible(HWND window, std::function<void(Id)> act, std::function<void(Id, std::wstring)> write);
    ~Accessible();
    LRESULT answer(WPARAM w, LPARAM l);  // WM_GETOBJECT
    void update(const std::vector<Element>& elements, Id focus);  // after each frame

private:
    std::shared_ptr<Shared> shared_;
};

}  // namespace dilim
