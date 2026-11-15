// YDesk-authored ABI/lifecycle fixture; no provider source or side effects.
#include <windows.h>
#include <cwchar>
#include "module_metadata_abi.h"
static unsigned created=0,destroyed=0,enabled=0,writes=0;
struct Fixture final:ModuleMetadataPrefix{
    const wchar_t* get_name()override{return L"YDesk test module";}
    const wchar_t* get_key()override{return L"YDesk.ModuleFixture";}
    bool get_config(wchar_t* b,int* count)override{
        if(!count)return false;constexpr wchar_t text[]=L"{\"scope\":\"fixture-only\"}";
        int needed=sizeof(text)/sizeof(wchar_t);if(!b||*count<needed){*count=needed;return false;}
        wcscpy_s(b,*count,text);*count=needed;return true;
    }
    void set_config(const wchar_t*)override{++writes;}
    void call_custom_action(const wchar_t*)override{}
    void enable()override{++enabled;}
    void disable()override{}
    bool is_enabled()override{return false;}
    void destroy()override{++destroyed;delete this;}
};
extern "C" __declspec(dllexport) ModuleMetadataPrefix* __cdecl powertoy_create(){++created;return new Fixture;}
extern "C" __declspec(dllexport) unsigned ydesk_fixture_abi(){return 0x59444D31;}
extern "C" __declspec(dllexport) unsigned ydesk_fixture_counts(unsigned field){return field==0?created:field==1?destroyed:field==2?enabled:writes;}
