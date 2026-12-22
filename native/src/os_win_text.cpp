// os::text_box on Windows: a dialog with a text field. The field is the system's own edit control, so keyboard layouts,
// input methods, the clipboard and undo are the ones the player has everywhere else.
#include "os.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>
#include <vector>

namespace d1::os {
namespace {
constexpr WORD kField = 100, kHint = 101, kTitle = 102;
struct Asked {
    const TextBox& box;
    std::u16string& text;
    const std::atomic<bool>& close;
};
const wchar_t* wide(const std::u16string& s) { return reinterpret_cast<const wchar_t*>(s.c_str()); }

INT_PTR CALLBACK handle(HWND window, UINT message, WPARAM w, LPARAM l) {
    auto* const a = reinterpret_cast<Asked*>(GetWindowLongPtrW(window, DWLP_USER));
    switch (message) {
    case WM_INITDIALOG: {
        auto* const asked = reinterpret_cast<Asked*>(l);
        SetWindowLongPtrW(window, DWLP_USER, l);
        SetDlgItemTextW(window, kTitle, wide(asked->box.title));
        SetDlgItemTextW(window, kHint, wide(asked->box.hint));
        SendDlgItemMessageW(window, kField, EM_LIMITTEXT, asked->box.max, 0);
        SetTimer(window, 1, 50, nullptr);
        SetForegroundWindow(window);
        SetFocus(GetDlgItem(window, kField));
        return FALSE;  // (the focus is set)
    }
    case WM_TIMER:
        if (a && a->close) EndDialog(window, IDCANCEL);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK && a) {
            const HWND field = GetDlgItem(window, kField);
            std::u16string text(size_t(GetWindowTextLengthW(field)) + 1, u'\0');
            text.resize(size_t(GetWindowTextW(field, reinterpret_cast<wchar_t*>(text.data()), int(text.size()))));
            a->text = std::move(text);
            EndDialog(window, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) return EndDialog(window, IDCANCEL), TRUE;
        return FALSE;
    default: return FALSE;
    }
}

// The dialog's template, in dialog units (a quarter of a character wide, an eighth high).
class Template {
public:
    Template(const wchar_t* caption, short width, short height, WORD items) {
        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SHELLFONT | DS_SETFOREGROUND;
        put(DLGTEMPLATE{style, WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, items, 0, 0, width, height});
        put(WORD(0)), put(WORD(0));  // no menu, the dialog class
        put(caption);
        put(WORD(10)), put(L"MS Shell Dlg");
    }
    void item(WORD kind, WORD id, DWORD style, short x, short y, short width, short height, const wchar_t* text) {
        data_.resize((data_.size() + 3) & ~size_t(3));
        put(DLGITEMTEMPLATE{WS_CHILD | WS_VISIBLE | style, 0, x, y, width, height, id});
        put(WORD(0xffff)), put(kind);
        put(text);
        put(WORD(0));
    }
    const DLGTEMPLATE* get() const { return reinterpret_cast<const DLGTEMPLATE*>(data_.data()); }

private:
    template <class T>
    void put(const T& v) { add(&v, sizeof v); }
    void put(const wchar_t* s) { add(s, (wcslen(s) + 1) * sizeof *s); }
    void add(const void* p, size_t n) {
        const size_t at = data_.size();
        data_.resize(at + n);
        std::memcpy(data_.data() + at, p, n);
    }
    std::vector<uint8_t> data_;  // (operator new aligns it to 16)
};
}  // namespace

bool text_box(const TextBox& box, std::u16string& text, const std::atomic<bool>& close) {
    constexpr WORD kButton = 0x80, kEdit = 0x81, kStatic = 0x82;
    Template t(L"Destiny", 240, 78, 5);
    t.item(kStatic, kTitle, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 8, 8, 224, 10, L"");
    t.item(kEdit, kField, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | (box.password ? ES_PASSWORD : 0), 8, 21, 224, 14, L"");
    t.item(kStatic, kHint, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | WS_DISABLED, 8, 39, 224, 10, L"");
    t.item(kButton, IDOK, WS_TABSTOP | BS_DEFPUSHBUTTON, 128, 57, 50, 14, L"OK");
    t.item(kButton, IDCANCEL, WS_TABSTOP | BS_PUSHBUTTON, 182, 57, 50, 14, L"Cancel");
    const HWND before = GetForegroundWindow();
    Asked asked{box, text, close};
    const INT_PTR result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), t.get(), nullptr, handle, reinterpret_cast<LPARAM>(&asked));
    if (before) SetForegroundWindow(before);
    return result == IDOK;
}

TextPicture text_picture(const std::string& text, int pixels, bool bold) {
    std::wstring w(text.size() + 1, 0);
    w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), w.data(), int(w.size()))));
    TextPicture p;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HFONT font = CreateFontW(-pixels, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (dc && font) {
        const HGDIOBJ font_before = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, w.data(), int(w.size()), &size);
        BITMAPINFO info{};
        info.bmiHeader = {sizeof info.bmiHeader, size.cx, -size.cy, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        const HBITMAP bitmap = size.cx > 0 && size.cy > 0 ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (bitmap) {
            const HGDIOBJ bitmap_before = SelectObject(dc, bitmap);
            SetTextColor(dc, RGB(255, 255, 255)), SetBkColor(dc, 0), SetBkMode(dc, OPAQUE);
            TextOutW(dc, 0, 0, w.data(), int(w.size()));
            GdiFlush();
            p.w = size.cx, p.h = size.cy;
            p.coverage.resize(size_t(p.w) * size_t(p.h));
            for (size_t i = 0; i < p.coverage.size(); ++i) p.coverage[i] = static_cast<const uint8_t*>(bits)[i * 4 + 1];
            SelectObject(dc, bitmap_before);
            DeleteObject(bitmap);
        }
        SelectObject(dc, font_before);
    }
    if (font) DeleteObject(font);
    if (dc) DeleteDC(dc);
    return p;
}

}  // namespace d1::os
