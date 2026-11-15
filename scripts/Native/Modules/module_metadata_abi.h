// Narrow metadata prefix of PowerToys' documented module interface.
// Reference: microsoft/PowerToys src/modules/interface/powertoy_module_interface.h
// No upstream implementation is included. This is NOT a full/stable plugin SDK.
// Only the YDesk-owned fixture executes this contract in R18; stock DLLs are
// mapped without code execution until settings/IPC/compiler ABI are isolated.
#pragma once
struct ModuleMetadataPrefix {
    virtual const wchar_t* get_name() = 0;
    virtual const wchar_t* get_key() = 0;
    virtual bool get_config(wchar_t*, int*) = 0;
    virtual void set_config(const wchar_t*) = 0;
    virtual void call_custom_action(const wchar_t*) = 0;
    virtual void enable() = 0;
    virtual void disable() = 0;
    virtual bool is_enabled() = 0;
    virtual void destroy() = 0;
};
using CreateModuleMetadata = ModuleMetadataPrefix* (__cdecl*)();
