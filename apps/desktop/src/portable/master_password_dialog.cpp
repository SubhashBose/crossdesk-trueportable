#include "portable/master_password_dialog.h"

#include <windows.h>

#include <cstring>
#include <vector>

namespace crossdesk::portable {
namespace {
constexpr UINT kIdleTimeoutMs = 120000;
constexpr int kMaxPassword = 256;
constexpr WORD kText = 100, kPassword = 101, kRepeat = 102, kMessage = 103;
constexpr WORD kButtonClass = 0x0080, kEditClass = 0x0081, kStaticClass = 0x0082;

struct Request {
  bool create;
  const std::function<std::string(const std::string&)>& submit;
  bool accepted = false;
};

// Builds the DLGTEMPLATE in memory, so no resource script has to change.
class Template {
 public:
  Template(const wchar_t* title, short width, short height) {
    DLGTEMPLATE dialog{};
    dialog.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | DS_SETFOREGROUND | WS_POPUP |
                   WS_CAPTION | WS_SYSMENU;
    dialog.dwExtendedStyle = WS_EX_TOPMOST | WS_EX_APPWINDOW;
    dialog.cx = width;
    dialog.cy = height;
    Append(&dialog, sizeof(dialog));
    Word(0);  // No menu.
    Word(0);  // Default dialog class.
    Text(title);
    Word(9);
    Text(L"Segoe UI");
  }

  void Add(WORD window_class, WORD id, const wchar_t* text, DWORD style, short x, short y,
           short width, short height) {
    if (data_.size() % 2) Word(0);  // Items are DWORD aligned.
    DLGITEMTEMPLATE item{};
    item.style = WS_CHILD | WS_VISIBLE | style;
    item.x = x;
    item.y = y;
    item.cx = width;
    item.cy = height;
    item.id = id;
    Append(&item, sizeof(item));
    Word(0xFFFF);
    Word(window_class);
    Text(text);
    Word(0);  // No creation data.
    // cdit follows style and dwExtendedStyle.
    ++data_[4];
  }

  const DLGTEMPLATE* Get() const { return reinterpret_cast<const DLGTEMPLATE*>(data_.data()); }

 private:
  void Word(WORD value) { data_.push_back(value); }
  void Text(const wchar_t* text) {
    do Word(static_cast<WORD>(*text));
    while (*text++);
  }
  void Append(const void* source, size_t bytes) {
    const size_t offset = data_.size();
    data_.resize(offset + bytes / sizeof(WORD));
    std::memcpy(data_.data() + offset, source, bytes);
  }
  std::vector<WORD> data_;
};

std::string ReadField(HWND dialog, int id) {
  wchar_t wide[kMaxPassword + 1]{};
  const int length = GetDlgItemTextW(dialog, id, wide, kMaxPassword + 1);
  std::string text(static_cast<size_t>(length) * 3, '\0');
  const int size = length ? WideCharToMultiByte(CP_UTF8, 0, wide, length, text.data(),
                                                static_cast<int>(text.size()), nullptr, nullptr)
                          : 0;
  SecureZeroMemory(wide, sizeof(wide));
  text.resize(static_cast<size_t>(size));
  return text;
}

void Wipe(std::string& text) { SecureZeroMemory(text.data(), text.size()); }

void ShowMessage(HWND dialog, const std::string& text) {
  SetDlgItemTextA(dialog, kMessage, text.c_str());  // Messages are ASCII.
}

void Submit(HWND dialog, Request& request) {
  auto password = ReadField(dialog, kPassword);
  std::string error;
  if (request.create) {
    auto repeat = ReadField(dialog, kRepeat);
    if (password != repeat) error = "The passwords do not match.";
    Wipe(repeat);
  }
  if (error.empty()) {
    ShowMessage(dialog, "Checking...");
    UpdateWindow(GetDlgItem(dialog, kMessage));
    error = request.submit(password);
  }
  Wipe(password);
  if (error.empty()) {
    request.accepted = true;
    EndDialog(dialog, IDOK);
    return;
  }
  ShowMessage(dialog, error);
  SendDlgItemMessageW(dialog, kPassword, EM_SETSEL, 0, -1);
  SetFocus(GetDlgItem(dialog, kPassword));
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_INITDIALOG:
      SetWindowLongPtrW(dialog, DWLP_USER, lparam);
      SendDlgItemMessageW(dialog, kPassword, EM_SETLIMITTEXT, kMaxPassword, 0);
      SendDlgItemMessageW(dialog, kRepeat, EM_SETLIMITTEXT, kMaxPassword, 0);
      SetTimer(dialog, 1, kIdleTimeoutMs, nullptr);
      SetForegroundWindow(dialog);
      SetFocus(GetDlgItem(dialog, kPassword));
      return FALSE;  // Focus is already set.
    case WM_TIMER:
      EndDialog(dialog, IDCANCEL);
      return TRUE;
    case WM_COMMAND:
      if (HIWORD(wparam) == EN_CHANGE) {
        SetTimer(dialog, 1, kIdleTimeoutMs, nullptr);
      } else if (LOWORD(wparam) == IDOK) {
        // Checking a password takes a moment. Do not let the timer expire then.
        KillTimer(dialog, 1);
        Submit(dialog, *reinterpret_cast<Request*>(GetWindowLongPtrW(dialog, DWLP_USER)));
        SetTimer(dialog, 1, kIdleTimeoutMs, nullptr);
      } else if (LOWORD(wparam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
      }
      return TRUE;
  }
  return FALSE;
}

DWORD WINAPI DialogThread(void* parameter) {
  auto& request = *static_cast<Request*>(parameter);
  const bool create = request.create;
  const short bottom = create ? 116 : 78;
  Template dialog(create ? L"CrossDesk - Create master password" : L"CrossDesk - Unlock passwords",
                  230, static_cast<short>(bottom + 22));
  constexpr DWORD edit = WS_TABSTOP | WS_BORDER | ES_PASSWORD | ES_AUTOHSCROLL;
  if (create) {
    dialog.Add(kStaticClass, kText,
               L"Choose a master password to protect the passwords saved in this folder. "
               L"It cannot be recovered. Cancel to continue without saving.",
               0, 8, 8, 214, 28);
    dialog.Add(kStaticClass, 0xFFFF, L"Master password:", 0, 8, 40, 214, 9);
    dialog.Add(kEditClass, kPassword, L"", edit, 8, 50, 214, 13);
    dialog.Add(kStaticClass, 0xFFFF, L"Repeat:", 0, 8, 68, 214, 9);
    dialog.Add(kEditClass, kRepeat, L"", edit, 8, 78, 214, 13);
  } else {
    dialog.Add(kStaticClass, kText,
               L"Enter the master password to use the passwords saved in this folder.",
               0, 8, 8, 214, 18);
    dialog.Add(kStaticClass, 0xFFFF, L"Master password:", 0, 8, 30, 214, 9);
    dialog.Add(kEditClass, kPassword, L"", edit, 8, 40, 214, 13);
  }
  dialog.Add(kStaticClass, kMessage, L"", 0, 8, static_cast<short>(bottom - 18), 214, 10);
  dialog.Add(kButtonClass, IDOK, create ? L"Create" : L"Unlock",
             WS_TABSTOP | BS_DEFPUSHBUTTON, 118, bottom, 50, 14);
  dialog.Add(kButtonClass, IDCANCEL, L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 172, bottom, 50, 14);
  DialogBoxIndirectParamW(GetModuleHandleW(nullptr), dialog.Get(), nullptr, DialogProc,
                          reinterpret_cast<LPARAM>(&request));
  return 0;
}
}  // namespace

bool AskMasterPassword(bool create,
                       const std::function<std::string(const std::string&)>& submit) {
  Request request{create, submit};
  // The dialog has no owner. Owning a window of a thread that is waiting here
  // would join their input queues and stop both.
  HANDLE thread = CreateThread(nullptr, 0, DialogThread, &request, 0, nullptr);
  if (!thread) return false;
  // Deliver only messages sent by other threads. Timers and posted messages
  // must not re-enter the UI, because the caller can hold its locks.
  for (;;) {
    const DWORD wait = MsgWaitForMultipleObjects(1, &thread, FALSE, 500, QS_SENDMESSAGE);
    if (wait == WAIT_OBJECT_0) break;
    if (wait == WAIT_FAILED) {
      WaitForSingleObject(thread, INFINITE);
      break;
    }
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
  }
  CloseHandle(thread);
  return request.accepted;
}

}  // namespace crossdesk::portable
