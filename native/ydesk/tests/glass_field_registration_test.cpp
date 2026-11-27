#include "../src/glass_field.h"

#include <cassert>
#include <cstdio>

int wmain() {
    auto makeFactory = [] {
        winrt::com_ptr<ID2D1Factory1> factory;
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, factory.put_void()));
        return factory;
    };
    auto registered = [](ID2D1Factory1* factory) {
        winrt::com_ptr<ID2D1Properties> properties;
        return SUCCEEDED(factory->GetEffectProperties(ydesk::CLSID_YGlassField, properties.put()));
    };

    auto first = makeFactory();
    assert(!registered(first.get()));
    assert(ydesk::RegisterGlassField(first.get()));
    assert(ydesk::RegisterGlassField(first.get()));

    // Simulate a replacement factory that happens to have the same address.
    // A second request must neither raise the registration count nor assume
    // that the registration still exists after it has been removed.
    winrt::check_hresult(first->UnregisterEffect(ydesk::CLSID_YGlassField));
    assert(!registered(first.get()));
    assert(ydesk::RegisterGlassField(first.get()));
    assert(registered(first.get()));

    auto second = makeFactory();
    assert(!registered(second.get()));
    assert(ydesk::RegisterGlassField(second.get()));
    assert(registered(second.get()));
    puts("PASS: repeated registration, registration loss, and a separate factory");
    return 0;
}
