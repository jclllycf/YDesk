// Run lifecycle work on the owning UI thread OUTSIDE cross-thread SendMessage.
// Caller waits for callback AND a return-to-message-loop barrier before unload.
#pragma once
#include <windows.h>
#include <atomic>
#include <exception>
#include <mutex>
#include <unordered_map>

namespace ydeskcc {
using UiTaskProc = void(WINAPI*)(void*);
struct UiTask {
    HWND window;
    UiTaskProc proc;
    void* parameter;
    HANDLE done;
    std::exception_ptr error;
};
inline UINT UiTaskMessage() { static UINT id=RegisterWindowMessageW(L"YDesk.UI.Lifecycle.20261107");return id; }
inline thread_local UiTask* t_runningUiTask = nullptr;
inline std::mutex g_uiTaskMutex;
inline std::unordered_map<DWORD, UiTask*> g_uiTasks;
inline LRESULT CALLBACK UiTaskHook(int code, WPARAM wp, LPARAM lp) {
    UiTask* completed = nullptr;
    if(code==HC_ACTION && wp==PM_REMOVE) {
        auto* msg=reinterpret_cast<MSG*>(lp);
        if(msg->message==UiTaskMessage() && msg->lParam) {
            UiTask* task=nullptr;
            { std::lock_guard guard(g_uiTaskMutex);auto it=g_uiTasks.find(GetCurrentThreadId());if(it!=g_uiTasks.end())task=it->second; }
            // Never dereference a pointer supplied by an unrecognized message.
            if(task && msg->lParam==reinterpret_cast<LPARAM>(task) && msg->hwnd==task->window) {
                msg->message=WM_NULL;msg->wParam=0;msg->lParam=0;
                t_runningUiTask=task;
                try { task->proc(task->parameter); } catch(...) { task->error=std::current_exception(); }
                t_runningUiTask=nullptr;
                completed=task;
            }
        }
    }
    auto result=CallNextHookEx(nullptr,code,wp,lp);
    if(completed) SetEvent(completed->done);  // no UI calls after notification
    return result;
}
inline bool RunUiTask(HWND window, UiTaskProc proc, void* parameter) {
    DWORD owner=0;DWORD thread=GetWindowThreadProcessId(window,&owner);
    if(!thread || owner!=GetCurrentProcessId())return false;
    if(thread==GetCurrentThreadId()) {
        if(InSendMessageEx(nullptr)&ISMEX_SEND)return false;
        proc(parameter);return true;
    }
    HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!done)return false;
    UiTask task{window,proc,parameter,done,{}};
    { std::lock_guard guard(g_uiTaskMutex);if(g_uiTasks.contains(thread)){CloseHandle(done);return false;}g_uiTasks[thread]=&task; }
    HHOOK hook=SetWindowsHookExW(WH_GETMESSAGE,UiTaskHook,nullptr,thread);
    if(!hook || !PostMessageW(window,UiTaskMessage(),0,reinterpret_cast<LPARAM>(&task))) {
        if(hook)UnhookWindowsHookEx(hook);
        { std::lock_guard guard(g_uiTaskMutex);g_uiTasks.erase(thread); }
        CloseHandle(done);return false;
    }
    // Like the original SendMessage lifecycle, this waits for the UI thread.
    // A timeout must NEVER free a queued task/DLL that could execute later.
    WaitForSingleObject(done,INFINITE);
    SendMessageW(window,WM_NULL,0,0);  // callback has returned before code can unload
    UnhookWindowsHookEx(hook);CloseHandle(done);
    { std::lock_guard guard(g_uiTaskMutex);g_uiTasks.erase(thread); }
    if(task.error)std::rethrow_exception(task.error);
    return true;
}
}  // namespace ydeskcc
