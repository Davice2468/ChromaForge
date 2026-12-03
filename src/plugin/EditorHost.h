// ChromaForge - modal editor host for the After Effects plug-in
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../core/Image.h"
#include "../engine/Effect.h"

#include <functional>
#include <string>

namespace cf {
namespace host {

struct EditorRequest {
    Image frame;                     // premultiplied host frame (any depth, engine-normalised)
    int bpc = 8;                     // project colour depth, 8 / 16 / 32
    std::wstring title = L"ChromaForge";
    HWND owner = nullptr;            // After Effects main window (may be null)
    std::function<Image()> refetch;  // re-reads the latest host frame
};

// Runs the editor modally. Returns true and fills `result` when the user
// applied, false when the editor was cancelled or could not be opened.
bool runEditor(const EditorRequest& request, const Chain& initial, Chain& result,
               std::wstring& error);

} // namespace host
} // namespace cf
