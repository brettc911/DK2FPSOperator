#include "MouseLook.h"

bool MouseLook::Sample(HWND window, const DK2ML_API& api, float& dx, float& dy) {
    dx = dy = 0;
    if (!window) return false;
    RECT client{};
    POINT cursor{};
    if (!GetClientRect(window, &client) || IsIconic(window) || !GetCursorPos(&cursor) ||
        client.right <= 0 || client.bottom <= 0) return false;
    POINT center{client.right / 2, client.bottom / 2};
    if (!ClientToScreen(window, &center)) return false;

    if (window != window_) {
        Release(api, false);
        SetLastError(ERROR_SUCCESS);
        auto old = SetClassLongPtrW(window, GCLP_HCURSOR, 0);
        if (old == 0 && GetLastError() != ERROR_SUCCESS) return false;
        window_ = window;
        savedCursor_ = reinterpret_cast<HCURSOR>(old);
        anchor_ = center;
        api.Log("input capture acquired (cursor recenter)");
    } else if (center.x == anchor_.x && center.y == anchor_.y) {
        dx = static_cast<float>(cursor.x - anchor_.x);
        dy = static_cast<float>(cursor.y - anchor_.y);
    }
    anchor_ = center;
    if (!SetCursorPos(center.x, center.y)) {
        Release(api, true);
        return false;
    }
    SetCursor(nullptr);
    return true;
}

void MouseLook::Release(const DK2ML_API& api, bool focused) {
    if (!window_) return;
    if (IsWindow(window_)) {
        SetClassLongPtrW(window_, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(savedCursor_));
        if (focused) {
            SetCursor(savedCursor_);
            POINT center{};
            Center(window_, center);
        }
    }
    window_ = nullptr;
    api.Log("input capture released (focused=%d)", focused ? 1 : 0);
}

bool MouseLook::Center(HWND window, POINT& clientPoint) {
    RECT bounds{};
    if (!window || IsIconic(window) || !GetClientRect(window, &bounds) ||
        bounds.right <= 0 || bounds.bottom <= 0) return false;
    clientPoint = {bounds.right / 2, bounds.bottom / 2};
    auto screenPoint = clientPoint;
    return ClientToScreen(window, &screenPoint) && SetCursorPos(screenPoint.x, screenPoint.y);
}
