#pragma once
#include <windows.h>
#include "dk2ml.h"

class MouseLook {
public:
    bool Sample(HWND window, const DK2ML_API& api, float& dx, float& dy);
    void Release(const DK2ML_API& api, bool focused);
    static bool Center(HWND window, POINT& clientPoint);
private:
    HWND window_ = nullptr;
    HCURSOR savedCursor_ = nullptr;
    POINT anchor_{};
};
