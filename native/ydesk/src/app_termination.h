// Explicit End task only. Close Window continues to send WM_CLOSE.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <memory>
#include <string>
#include <vector>

namespace ydesk {
class AppTaskTargets {
public:
    ~AppTaskTargets() { for (HANDLE process : m_processes) CloseHandle(process); }
    AppTaskTargets() = default;
    AppTaskTargets(AppTaskTargets const&) = delete;
    bool Empty() const { return m_processes.empty(); }
    static std::shared_ptr<AppTaskTargets> Capture(std::wstring const& image) {
        auto targets=std::make_shared<AppTaskTargets>();
        wchar_t windows[32768]{}, self[32768]{};
        GetWindowsDirectoryW(windows,32768); GetModuleFileNameW(nullptr,self,32768);
        std::wstring system=std::wstring(windows)+L"\\";
        auto slash=image.find_last_of(L"\\/");
        auto name=slash==std::wstring::npos?image:image.substr(slash+1);
        if(image.empty() || slash==std::wstring::npos || !_wcsicmp(image.c_str(),self) ||
           !_wcsnicmp(image.c_str(),system.c_str(),system.size())) return targets;
        // Shared runtimes do not identify an app by executable alone.
        for(auto host:{L"dotnet.exe",L"python.exe",L"pythonw.exe",L"java.exe",L"javaw.exe",L"rundll32.exe",L"dllhost.exe",L"explorer.exe"})
            if(!_wcsicmp(name.c_str(),host)) return targets;
        DWORD session=0; if(!ProcessIdToSessionId(GetCurrentProcessId(),&session)) return targets;
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snapshot==INVALID_HANDLE_VALUE) return targets;
        PROCESSENTRY32W entry{sizeof(entry)};
        for(BOOL ok=Process32FirstW(snapshot,&entry);ok;ok=Process32NextW(snapshot,&entry)) {
            if(entry.th32ProcessID==GetCurrentProcessId() || _wcsicmp(entry.szExeFile,name.c_str())) continue;
            DWORD otherSession=0;
            if(!ProcessIdToSessionId(entry.th32ProcessID,&otherSession) || otherSession!=session) continue;
            HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE|SYNCHRONIZE,FALSE,entry.th32ProcessID);
            if(!process) continue;
            wchar_t path[32768]{}; DWORD size=32768; BOOL critical=TRUE;
            if(QueryFullProcessImageNameW(process,0,path,&size) && !_wcsicmp(path,image.c_str()) &&
               IsProcessCritical(process,&critical) && !critical && WaitForSingleObject(process,0)==WAIT_TIMEOUT)
                targets->m_processes.push_back(process);
            else CloseHandle(process);
        }
        CloseHandle(snapshot);
        return targets;
    }
    // Handles retain identity across PID reuse. Never reopen by PID or kill by basename.
    unsigned End() const {
        unsigned failed=0;
        for(HANDLE process:m_processes)
            if(WaitForSingleObject(process,0)==WAIT_TIMEOUT && !TerminateProcess(process,1)) ++failed;
        return failed;
    }
private:
    std::vector<HANDLE> m_processes;
};
}
