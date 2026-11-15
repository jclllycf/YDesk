// YDesk's process-isolated host for the audited, source-patched FindMyMouse.
// Built by MSVC against the complete pinned PowerToys interface, not a guessed
// prefix vtable. Stock provider DLLs are refused before executing their code.
#include <windows.h>
#include <roapi.h>
#include <sddl.h>
#include <bcrypt.h>
#include <optional>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <interface/powertoy_module_interface.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <thread>
#include <algorithm>
#include <stdexcept>

namespace fs = std::filesystem;
struct Handle {
    HANDLE value{};
    explicit Handle(HANDLE h = nullptr) : value(h) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(Handle const&) = delete;
    Handle& operator=(Handle const&) = delete;
};
static std::wstring Error(HRESULT hr) { std::wostringstream s; s << L"0x" << std::hex << static_cast<unsigned long>(hr); return s.str(); }
static unsigned long long CreationTime(HANDLE process) {
    FILETIME c{}, e{}, k{}, u{};
    if (!GetProcessTimes(process, &c, &e, &k, &u)) return 0;
    return (static_cast<unsigned long long>(c.dwHighDateTime) << 32) | c.dwLowDateTime;
}
static std::wstring Sid() {
    Handle token; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value)) throw std::runtime_error("token");
    DWORD bytes{}; GetTokenInformation(token.value, TokenUser, nullptr, 0, &bytes);
    std::vector<BYTE> data(bytes);
    if (!GetTokenInformation(token.value, TokenUser, data.data(), bytes, &bytes)) throw std::runtime_error("user");
    LPWSTR text{};
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid, &text)) throw std::runtime_error("sid");
    std::wstring result(text); LocalFree(text); return result;
}
static std::wstring Digest(std::wstring const& value) {
    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) throw std::runtime_error("sha256");
    BYTE hash[32]{};
    NTSTATUS status = BCryptHash(algorithm, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(value.data())),
        static_cast<ULONG>(value.size() * sizeof(wchar_t)), hash, sizeof(hash));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("sha256");
    std::wostringstream result; result << std::hex << std::setfill(L'0');
    for (BYTE b : hash) result << std::setw(2) << static_cast<unsigned>(b);
    return result.str();
}
struct Security {
    PSECURITY_DESCRIPTOR descriptor{};
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, FALSE};
    explicit Security(std::wstring const& sid) {
        std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;" + sid + L")";
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) throw std::runtime_error("security");
        attributes.lpSecurityDescriptor = descriptor;
    }
    ~Security() { if (descriptor) LocalFree(descriptor); }
};
static fs::path OwnedRoot(std::wstring const& argument) {
    fs::path result = fs::path(argument).lexically_normal();
    std::wstring text = result.wstring();
    if (!result.is_absolute() || text.size() < 3 || text[1] != L':' || text[2] != L'\\') throw std::runtime_error("root must be an absolute local drive path");
    while (text.size() > 3 && (text.back() == L'\\' || text.back() == L'/')) text.pop_back();
    result = text;
    fs::path p = result;
    for (auto part : {L"FindMyMouse", L"Modules", L"YDesk"}) {
        if (_wcsicmp(p.filename().c_str(), part)) throw std::runtime_error("root must end in YDesk\\Modules\\FindMyMouse");
        p = p.parent_path();
    }
    for (p = result; !p.empty(); p = p.parent_path()) {
        DWORD attrs = GetFileAttributesW(p.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) || !(attrs & FILE_ATTRIBUTE_DIRECTORY))) throw std::runtime_error("root has a reparse or non-directory ancestor");
        if (p == p.root_path()) break;
    }
    return result;
}
struct Options {
    std::wstring command, root;
    DWORD parent{}, duration{}, triggerAfter{};
    unsigned long long parentStart{};
    bool activate{};
};
static Options Parse(int argc, wchar_t** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        auto value = [&]() -> wchar_t const* { if (++i >= argc) throw std::runtime_error("missing option value"); return argv[i]; };
        auto number = [&]() { wchar_t* end{}; auto n = wcstoull(value(), &end, 10); if (!end || *end) throw std::runtime_error("invalid integer"); return n; };
        if (a == L"--run" || a == L"--start" || a == L"--trigger" || a == L"--stop" || a == L"--status" || a == L"--reload") { if (!o.command.empty()) throw std::runtime_error("one command required"); o.command = a; }
        else if (a == L"--root") o.root = value();
        else if (a == L"--parent") o.parent = static_cast<DWORD>(number());
        else if (a == L"--parent-start") o.parentStart = number();
        else if (a == L"--run-for-ms") o.duration = static_cast<DWORD>(number());
        else if (a == L"--trigger-after-ms") o.triggerAfter = static_cast<DWORD>(number());
        else if (a == L"--activate") o.activate = true;
        else throw std::runtime_error("unknown option");
    }
    if (o.root.empty() || o.command.empty()) throw std::runtime_error("command and --root required");
    if ((o.command == L"--run" || o.command == L"--start") && !o.parent && !o.duration) throw std::runtime_error("persistent run requires --parent");
    if (o.duration > 3600000 || o.triggerAfter > 3600000) throw std::runtime_error("test duration exceeds one hour");
    return o;
}

// Map-only inspection never executes DllMain, global constructors or imports.
static bool HasOwnedExports(fs::path const& file) {
    HMODULE mapped = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    if (!mapped) return false;
    auto base = reinterpret_cast<BYTE const*>(reinterpret_cast<ULONG_PTR>(mapped) & ~ULONG_PTR(3));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER const*>(base);
    bool valid = dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 && dos->e_lfanew < 1024 * 1024;
    auto nt = valid ? reinterpret_cast<IMAGE_NT_HEADERS64 const*>(base + dos->e_lfanew) : nullptr;
    valid = valid && nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    if (valid) {
        DWORD size = nt->OptionalHeader.SizeOfImage;
        auto inside = [&](DWORD at, size_t length) { return at < size && length <= size - at; };
        DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
        valid = rva && inside(rva, sizeof(IMAGE_EXPORT_DIRECTORY));
        if (valid) {
            auto exports = reinterpret_cast<IMAGE_EXPORT_DIRECTORY const*>(base + rva);
            valid = exports->NumberOfNames < 100000 && inside(exports->AddressOfNames, size_t(exports->NumberOfNames) * sizeof(DWORD));
            if (valid) {
                auto names = reinterpret_cast<DWORD const*>(base + exports->AddressOfNames);
                std::vector<std::string> expected{"powertoy_create", "YDeskFindMyMouseContractVersion", "YDeskFindMyMouseInitialize", "YDeskFindMyMouseShutdown", "YDeskFindMyMouseStatus"};
                for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
                    if (!inside(names[i], 1)) continue;
                    auto text = reinterpret_cast<char const*>(base + names[i]);
                    if (!memchr(text, 0, size - names[i])) continue;
                    expected.erase(std::remove(expected.begin(), expected.end(), text), expected.end());
                }
                valid = expected.empty();
            }
        }
    }
    FreeLibrary(mapped); return valid;
}
static void WriteUtf8(fs::path const& path, std::wstring const& text) {
    int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string encoded(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), encoded.data(), count, nullptr, nullptr);
    fs::path temp = path.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    { std::ofstream out(temp, std::ios::binary | std::ios::trunc); out.write(encoded.data(), encoded.size()); if (!out) throw std::runtime_error("write owned host state"); }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("publish owned host state");
}
static std::wstring ReadUtf8(fs::path const& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    input.seekg(0, std::ios::end); auto count = input.tellg(); input.seekg(0);
    if (count < 0 || count > 1024 * 1024) throw std::runtime_error("owned JSON file too large");
    std::string bytes(static_cast<size_t>(count), '\0'); input.read(bytes.data(), bytes.size());
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3);
    int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (!chars && !bytes.empty()) throw std::runtime_error("owned JSON is not UTF-8");
    std::wstring result(chars, L'\0'); MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), result.data(), chars);
    return result;
}
static bool ReadyState(fs::path const& root, DWORD* pidOut = nullptr, HWND* windowOut = nullptr) {
    try {
        auto text = ReadUtf8(root / L"host-status.json");
        if (text.find(L"\"state\":\"ready\"") == std::wstring::npos) return false;
        auto integer = [&](wchar_t const* key) {
            auto at = text.find(std::wstring(L"\"") + key + L"\":");
            if (at == std::wstring::npos) return 0ull;
            at = text.find(L':', at) + 1; return std::stoull(text.substr(at));
        };
        DWORD pid = static_cast<DWORD>(integer(L"pid"));
        HWND window = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(integer(L"window")));
        Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        if (!process.value || WaitForSingleObject(process.value, 0) != WAIT_TIMEOUT || CreationTime(process.value) != integer(L"creationTime")) return false;
        DWORD owner{}; GetWindowThreadProcessId(window, &owner);
        if (!window || !IsWindow(window) || owner != pid) return false;
        if (pidOut) *pidOut = pid; if (windowOut) *windowOut = window;
        return true;
    } catch (...) { return false; }
}
static void ApplyOwnedConfig(PowertoyModuleIface* module, fs::path const& root) {
    using namespace winrt::Windows::Data::Json;
    auto text = ReadUtf8(root / L"settings.json");
    JsonObject config = text.empty() ? JsonObject{} : JsonObject::Parse(text);
    JsonObject properties = config.HasKey(L"properties") ? config.GetNamedObject(L"properties") : JsonObject{};
    JsonObject method; method.Insert(L"value", JsonValue::CreateNumberValue(3));
    properties.Insert(L"activation_method", method);
    config.Insert(L"properties", properties);
    config.Insert(L"name", JsonValue::CreateStringValue(L"FindMyMouse"));
    config.Insert(L"version", JsonValue::CreateStringValue(L"1.1"));
    module->set_config(config.Stringify().c_str());
}
static void State(fs::path const& root, wchar_t const* state, DWORD thread = 0, HWND hwnd = nullptr, HRESULT hr = S_OK) {
    std::wostringstream json;
    json << L"{\"schema\":1,\"module\":\"find-mouse\",\"state\":\"" << state
         << L"\",\"pid\":" << GetCurrentProcessId() << L",\"creationTime\":" << CreationTime(GetCurrentProcess())
         << L",\"uiThread\":" << thread << L",\"window\":" << reinterpret_cast<ULONG_PTR>(hwnd)
         << L",\"hresult\":\"" << Error(hr) << L"\",\"activation\":\"owned-event-only\"}\n";
    WriteUtf8(root / L"host-status.json", json.str());
    std::wcout << json.str() << std::flush;
}
static bool PumpWait(HANDLE wait, DWORD timeout) {
    ULONGLONG end = GetTickCount64() + timeout;
    for (;;) {
        DWORD left = static_cast<DWORD>(std::min<ULONGLONG>(timeout, end > GetTickCount64() ? end - GetTickCount64() : 0));
        DWORD result = MsgWaitForMultipleObjects(1, &wait, FALSE, left, QS_ALLINPUT);
        if (result == WAIT_OBJECT_0) return true;
        if (result != WAIT_OBJECT_0 + 1) return false;
        MSG msg{}; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
}

int wmain(int argc, wchar_t** argv) {
    try {
        Options o = Parse(argc, argv);
        fs::path root = OwnedRoot(o.root);
        std::wstring identity = root.wstring(); std::transform(identity.begin(), identity.end(), identity.begin(), towlower);
        DWORD session{}; ProcessIdToSessionId(GetCurrentProcessId(), &session);
        auto sid = Sid();
        std::wstring prefix = L"Local\\YDesk.FindMyMouse." + Digest(sid + L"|" + std::to_wstring(session) + L"|" + identity);
        Security security(sid);
        if (o.command == L"--start") {
            Handle ready(CreateEventW(&security.attributes, TRUE, FALSE, (prefix + L".ready").c_str()));
            if (!ready.value) return 4;
            if (!ReadyState(root)) {
                wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, ARRAYSIZE(self));
                // Windows filenames cannot contain a quote; root is normalized
                // and never ends in a backslash. No command shell is involved.
                std::wstring command = L"\"" + std::wstring(self) + L"\" --run --root \"" + root.wstring() + L"\" --parent " + std::to_wstring(o.parent);
                if (o.parentStart) command += L" --parent-start " + std::to_wstring(o.parentStart);
                if (o.duration) command += L" --run-for-ms " + std::to_wstring(o.duration);
                STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION info{};
                if (!CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) return 5;
                Handle process(info.hProcess), thread(info.hThread);
                ULONGLONG deadline = GetTickCount64() + 10000;
                while (!ReadyState(root) && GetTickCount64() < deadline) {
                    if (WaitForSingleObject(process.value, 25) == WAIT_OBJECT_0) {
                        DWORD code{}; GetExitCodeProcess(process.value, &code);
                        // A competing launcher may have created the one shared
                        // host first. Its instance is allowed to finish opening.
                        if (code) return static_cast<int>(code);
                        if (!PumpWait(ready.value, 1000)) break;
                    }
                }
                if (!ReadyState(root)) return 6;
            }
            if (o.activate) {
                Handle trigger(OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".trigger").c_str()));
                if (!trigger.value || !SetEvent(trigger.value)) return 4;
            }
            std::wcout << L"{\"ready\":true,\"activated\":" << (o.activate ? L"true" : L"false") << L"}\n";
            return 0;
        }
        if (o.command != L"--run") {
            Handle ready(OpenEventW(SYNCHRONIZE, FALSE, (prefix + L".ready").c_str()));
            DWORD pid{}; HWND window{};
            bool isReady = ready.value && WaitForSingleObject(ready.value, 0) == WAIT_OBJECT_0 && ReadyState(root, &pid, &window);
            if (o.command == L"--status") { std::wcout << L"{\"ready\":" << (isReady ? L"true" : L"false") << L",\"pid\":" << pid << L",\"window\":" << reinterpret_cast<ULONG_PTR>(window) << L"}\n"; return isReady ? 0 : 3; }
            Handle action(OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + (o.command == L"--stop" ? L".stop" : o.command == L"--reload" ? L".reload" : L".trigger")).c_str()));
            if (!action.value || (o.command != L"--stop" && !isReady)) return 3;
            return SetEvent(action.value) ? 0 : 4;
        }
        Handle mutex(CreateMutexW(&security.attributes, FALSE, (prefix + L".instance").c_str()));
        if (!mutex.value) throw std::runtime_error("instance mutex");
        bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
        if (existing) {
            if (!o.activate) return 0;
            Handle ready(CreateEventW(&security.attributes, TRUE, FALSE, (prefix + L".ready").c_str()));
            if (!ready.value || !PumpWait(ready.value, 10000) || !ReadyState(root)) return 3;
            Handle trigger(OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".trigger").c_str()));
            return trigger.value && SetEvent(trigger.value) ? 0 : 4;
        }
        Handle parent(o.parent ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, o.parent) : nullptr);
        if (o.parent && (!parent.value || WaitForSingleObject(parent.value, 0) == WAIT_OBJECT_0 || (o.parentStart && CreationTime(parent.value) != o.parentStart))) throw std::runtime_error("parent lifetime mismatch");
        Handle stop(CreateEventW(&security.attributes, TRUE, FALSE, (prefix + L".stop").c_str()));
        Handle ready(CreateEventW(&security.attributes, TRUE, FALSE, (prefix + L".ready").c_str()));
        Handle trigger(CreateEventW(&security.attributes, FALSE, FALSE, (prefix + L".trigger").c_str()));
        Handle reload(CreateEventW(&security.attributes, FALSE, FALSE, (prefix + L".reload").c_str()));
        if (!stop.value || !ready.value || !trigger.value || !reload.value) throw std::runtime_error("control events");
        ResetEvent(stop.value); ResetEvent(ready.value); ResetEvent(trigger.value);
        wchar_t modulePath[32768]{}; GetModuleFileNameW(nullptr, modulePath, ARRAYSIZE(modulePath));
        fs::path payload = fs::path(modulePath).parent_path();
        fs::path dllPath = payload / L"YDesk.FindMyMouse.dll";
        if (!HasOwnedExports(dllPath)) throw std::runtime_error("refusing unmarked, stock or incompatible module");
        fs::create_directories(root);
        State(root, L"starting");
        HRESULT apartment = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(apartment)) throw std::runtime_error("RoInitialize");
        SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS);
        auto directory = AddDllDirectory(payload.c_str());
        HMODULE dll = LoadLibraryExW(dllPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS);
        if (!dll) { State(root, L"load-failed", 0, nullptr, HRESULT_FROM_WIN32(GetLastError())); RoUninitialize(); return 5; }
        auto version = reinterpret_cast<UINT(__cdecl*)()>(GetProcAddress(dll, "YDeskFindMyMouseContractVersion"));
        auto initialize = reinterpret_cast<HRESULT(__cdecl*)(wchar_t const*, wchar_t const*)>(GetProcAddress(dll, "YDeskFindMyMouseInitialize"));
        auto shutdown = reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(dll, "YDeskFindMyMouseShutdown"));
        auto status = reinterpret_cast<HRESULT(__cdecl*)(DWORD*, HWND*, BOOL*)>(GetProcAddress(dll, "YDeskFindMyMouseStatus"));
        auto create = reinterpret_cast<powertoy_create_func>(GetProcAddress(dll, "powertoy_create"));
        HRESULT hr = version && version() == 1 ? initialize(root.c_str(), (prefix + L".trigger").c_str()) : E_NOINTERFACE;
        PowertoyModuleIface* module{};
        int exitCode = 0;
        try {
            if (FAILED(hr)) throw std::runtime_error("owned initialization rejected");
            module = create(); if (!module) throw std::runtime_error("factory returned null");
            if (std::wstring(module->get_key()) != L"FindMyMouse" || module->is_enabled()) throw std::runtime_error("module identity or initial state mismatch");
            int chars{}; module->get_config(nullptr, &chars);
            if (chars > 0 && chars <= 1024 * 1024) {
                std::vector<wchar_t> config(chars);
                if (module->get_config(config.data(), &chars)) WriteUtf8(root / L"module-config-schema.json", config.data());
            }
            // Do not compete with the user's installed provider's Ctrl/shake
            // handling. Only our namespaced event triggers this owned module.
            ApplyOwnedConfig(module, root);
            module->enable();
            ULONGLONG deadline = GetTickCount64() + 10000;
            DWORD uiThread{}; HWND window{}; BOOL running{};
            do {
                hr = status(&uiThread, &window, &running);
                if (FAILED(hr) && hr != E_PENDING) break;
                if (running && window && IsWindow(window)) break;
                if (WaitForSingleObject(stop.value, 25) == WAIT_OBJECT_0 || (parent.value && WaitForSingleObject(parent.value, 0) == WAIT_OBJECT_0)) break;
            } while (GetTickCount64() < deadline);
            DWORD windowPid{}; if (window) GetWindowThreadProcessId(window, &windowPid);
            if (FAILED(hr) || !running || !window || !uiThread || windowPid != GetCurrentProcessId()) throw std::runtime_error("module did not reach real window readiness");
            State(root, L"ready", uiThread, window);
            SetEvent(ready.value);
            if (o.activate) SetEvent(trigger.value);
            ULONGLONG started = GetTickCount64();
            bool autoTriggered = !o.triggerAfter;
            for (;;) {
                DWORD timeout = INFINITE;
                ULONGLONG elapsed = GetTickCount64() - started;
                if (o.duration) { if (elapsed >= o.duration) break; timeout = static_cast<DWORD>(o.duration - elapsed); }
                if (!autoTriggered) {
                    if (elapsed >= o.triggerAfter) { SetEvent(trigger.value); autoTriggered = true; }
                    else timeout = std::min(timeout, static_cast<DWORD>(o.triggerAfter - elapsed));
                }
                HANDLE waits[]{stop.value, reload.value, parent.value}; DWORD count = parent.value ? 3 : 2;
                DWORD result = MsgWaitForMultipleObjects(count, waits, FALSE, timeout, QS_ALLINPUT);
                if (result == WAIT_OBJECT_0 + 1) { ApplyOwnedConfig(module, root); continue; }
                if (result >= WAIT_OBJECT_0 && result < WAIT_OBJECT_0 + count) break;
                if (result == WAIT_OBJECT_0 + count) { MSG msg{}; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
                else if (result != WAIT_TIMEOUT) { exitCode = 9; break; }
            }
        } catch (std::exception const& e) { std::cerr << e.what() << "\n"; State(root, L"failed", 0, nullptr, FAILED(hr) ? hr : E_FAIL); exitCode = 6; }
        catch (...) { State(root, L"failed", 0, nullptr, E_FAIL); exitCode = 6; }
        ResetEvent(ready.value);
        State(root, L"stopping");
        // Never FreeLibrary while provider worker threads are alive. If an
        // owned cleanup hangs, end this isolated process; the DLL is not
        // detached beneath a running hook or dispatcher thread.
        Handle cleaned(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        std::thread guard([done = cleaned.value] { if (WaitForSingleObject(done, 10000) != WAIT_OBJECT_0) TerminateProcess(GetCurrentProcess(), 22); });
        bool joined = false;
        try {
            if (module) module->disable();
            HRESULT stopped = shutdown();
            DWORD thread{}; HWND window{}; BOOL running = TRUE;
            HRESULT checked = status(&thread, &window, &running);
            joined = SUCCEEDED(stopped) && SUCCEEDED(checked) && !running && !thread && !window;
            if (joined && module) { module->destroy(); module = nullptr; }
        } catch (...) { joined = false; }
        SetEvent(cleaned.value); guard.join();
        if (!joined) { State(root, L"shutdown-failed", 0, nullptr, E_FAIL); TerminateProcess(GetCurrentProcess(), 23); return 23; }
        FreeLibrary(dll);
        if (directory) RemoveDllDirectory(directory);
        RoUninitialize();
        State(root, L"stopped");
        return exitCode;
    } catch (std::exception const& e) { std::cerr << "owned-module-host: " << e.what() << "\n"; return 2; }
}
