// Native Windows launcher for the portable Asset Preview bundle.
// Runs the bundled Python client without requiring a host Python installation.
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>

namespace {

bool fileExists(const std::wstring& path) {
    const DWORD attrs = ::GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring quoteArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            out.push_back(ch);
            backslashes = 0;
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

std::wstring directoryOf(const std::wstring& path) {
    const size_t sep = path.find_last_of(L"\\/");
    return sep == std::wstring::npos ? L"." : path.substr(0, sep);
}

int runLauncher(int argc, wchar_t** argv) {
    std::wstring exePath(4096, L'\0');
    const DWORD len = ::GetModuleFileNameW(nullptr, exePath.data(), DWORD(exePath.size()));
    if (len == 0 || len >= exePath.size()) return 1;
    exePath.resize(len);
    const std::wstring root = directoryOf(exePath);

#ifdef ASSET_PREVIEW_GUI_LAUNCHER
    std::wstring python = root + L"\\python\\pythonw.exe";
    if (!fileExists(python)) python = root + L"\\python\\python.exe";
#else
    std::wstring python = root + L"\\python\\python.exe";
#endif
    std::wstring script = root + L"\\bin\\client.py";
    if (!fileExists(script)) script = root + L"\\bin\\asset-preview";

    if (!fileExists(python) || !fileExists(script)) {
#ifdef ASSET_PREVIEW_GUI_LAUNCHER
        ::MessageBoxW(nullptr, L"Asset Preview bundle is incomplete (missing python or client script).",
            L"Asset Preview", MB_OK | MB_ICONERROR);
#else
        const char msg[] = "asset-preview: incomplete bundle (missing python or client script)\n";
        DWORD written = 0;
        ::WriteFile(::GetStdHandle(STD_ERROR_HANDLE), msg, DWORD(sizeof(msg) - 1), &written, nullptr);
#endif
        return 1;
    }

    ::SetEnvironmentVariableW(L"ASSET_PREVIEW_BUNDLE_ROOT", root.c_str());
    ::SetEnvironmentVariableW(L"PYTHONNOUSERSITE", L"1");
    ::SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

    std::wstring cmdline = quoteArg(python) + L" " + quoteArg(script);
    for (int i = 1; i < argc; ++i) {
        cmdline.push_back(L' ');
        cmdline += quoteArg(argv[i]);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD flags = 0;
#ifdef ASSET_PREVIEW_GUI_LAUNCHER
    flags |= CREATE_NO_WINDOW;
#endif
    std::vector<wchar_t> mutableCmd(cmdline.begin(), cmdline.end());
    mutableCmd.push_back(L'\0');

    if (!::CreateProcessW(python.c_str(), mutableCmd.data(), nullptr, nullptr, TRUE,
            flags, nullptr, nullptr, &si, &pi)) {
        return 1;
    }
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    ::GetExitCodeProcess(pi.hProcess, &exitCode);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return int(exitCode);
}

}

#ifdef ASSET_PREVIEW_GUI_LAUNCHER
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    wchar_t** argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    const int code = argv ? runLauncher(argc, argv) : 1;
    if (argv) ::LocalFree(argv);
    return code;
}
#else
int main() {
    int argc = 0;
    wchar_t** argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    const int code = argv ? runLauncher(argc, argv) : 1;
    if (argv) ::LocalFree(argv);
    return code;
}
#endif
