
#include "System/pch.h"
#include "System/CherrySprout.h"

#include "System/Config.h"
#include "System/Win32App.h"
#include "Utils/Helper.h"

void InitializeDebugOutput()
{
    AllocConsole();
    FILE* fp;
    freopen_s(&fp, "CONOUT$", "w", stdout);

    const HWND consoleWindow = GetConsoleWindow();
    SetWindowPos(
        consoleWindow,
        nullptr,
        100, 200,       // X, Y position
        1700, 900,   // Width, Height
        SWP_NOMOVE | SWP_NOZORDER
    );

    const HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    const COORD bufferSize = { 120, 40 };
    SetConsoleScreenBufferSize(console, bufferSize);

    CherryPrint("Console Window Initialised");
}

int CherrySprout::Run(App& app, const HINSTANCE hInstance, const LPSTR args, const int nCmdShow)
{
    V(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

#if !NDEBUG
    InitializeDebugOutput();
#endif

    Config::ParseCommandLineArgs(args);

    const int result = Win32App::Run(&app, hInstance, nCmdShow);

    CoUninitialize();

    return result;
}
