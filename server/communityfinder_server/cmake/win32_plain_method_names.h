// Force-included (/FI) on Windows into the honuware sources named in the top-level
// CMakeLists.txt, and nowhere else. Not for #include.
//
// <windows.h> has `#define SendMessage SendMessageA` and `#define GetMessage
// GetMessageA`. honuware's helpdesk has methods with those names
// (Assistant::TurnRunner::SendMessage, TableHelpers::AssistantMessages::GetMessage).
// The files that define them never see <windows.h>, so they define SendMessage and
// GetMessage. A file that includes Crow first does see it, so it declares and calls
// SendMessageA and GetMessageA, which nothing defines: LNK2019, on Windows only.
//
// Including <windows.h> here, first, and dropping the two macros leaves the file with
// the names as written. Its later includes of <windows.h> do nothing (include guard),
// so the macros don't come back.
#pragma once

#ifdef _WIN32

// As Asio sets them, so what follows sees the same <windows.h> it would have.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

// winsock2.h before windows.h: the other way round brings in winsock.h, which Asio
// refuses.
#include <winsock2.h>
#include <windows.h>

#undef SendMessage
#undef GetMessage

#endif  // _WIN32
