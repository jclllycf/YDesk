#include "../src/app_termination.h"
#include <cassert>
#include <cstdio>
#include <filesystem>

int wmain(int argc,wchar_t** argv) {
    if(argc>1 && std::wstring(argv[1])==L"--child") { Sleep(30000); return 0; }
    wchar_t self[32768]{}; GetModuleFileNameW(nullptr,self,32768);
    auto dir=std::filesystem::path(self).parent_path();
    auto a=dir/L"task-fixture-a"/L"fixture.exe", b=dir/L"task-fixture-b"/L"fixture.exe";
    std::filesystem::create_directories(a.parent_path()); std::filesystem::create_directories(b.parent_path());
    assert(CopyFileW(self,a.c_str(),FALSE)); assert(CopyFileW(self,b.c_str(),FALSE));
    auto start=[](std::filesystem::path const& path) {
        STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
        auto cmd=L"\""+path.wstring()+L"\" --child";
        assert(CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi));
        CloseHandle(pi.hThread); return pi;
    };
    auto one=start(a), two=start(a), other=start(b);
    auto targets=ydesk::AppTaskTargets::Capture(a.wstring()); assert(!targets->Empty());
    assert(ydesk::AppTaskTargets::Capture(self)->Empty());
    assert(ydesk::AppTaskTargets::Capture(L"C:\\Windows\\explorer.exe")->Empty());
    assert(ydesk::AppTaskTargets::Capture(L"D:\\App\\dotnet.exe")->Empty());
    assert(targets->End()==0);
    assert(WaitForSingleObject(one.hProcess,3000)==WAIT_OBJECT_0);
    assert(WaitForSingleObject(two.hProcess,3000)==WAIT_OBJECT_0);
    assert(WaitForSingleObject(other.hProcess,0)==WAIT_TIMEOUT);
    assert(targets->End()==0); // exited handles remain harmless
    TerminateProcess(other.hProcess,0); WaitForSingleObject(other.hProcess,3000);
    for(auto h:{one.hProcess,two.hProcess,other.hProcess}) CloseHandle(h);
    puts("PASS exact executable identity, all background instances, same-name isolation, protected targets, stale handles");
}
