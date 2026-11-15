// A small, generic Direct2D effect description that Windows.UI.Composition
// can compile into an effect brush (blur, saturation, exposure...).
#pragma once

#include "interop.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.Composition.h>

#include <string>
#include <vector>

namespace ydesk {

namespace wge = winrt::Windows::Graphics::Effects;

class D2DEffect : public winrt::implements<D2DEffect, wge::IGraphicsEffect, wge::IGraphicsEffectSource,
                                           interop::IGraphicsEffectD2D1Interop> {
public:
    struct Property {
        std::wstring name;  // optional animatable name, mapped to its index
        winrt::Windows::Foundation::IInspectable value;
    };

    D2DEffect(GUID clsid, winrt::hstring name) : m_clsid(clsid), m_name(std::move(name)) {}

    // Properties are stored in Direct2D index order.
    void AddProperty(std::wstring name, winrt::Windows::Foundation::IInspectable value) {
        m_properties.push_back({std::move(name), std::move(value)});
    }
    void AddSource(wge::IGraphicsEffectSource const& source) { m_sources.push_back(source); }

    winrt::hstring Name() { return m_name; }
    void Name(winrt::hstring const& name) { m_name = name; }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) override {
        *id = m_clsid;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index,
                                                      interop::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) override {
        for (UINT i = 0; i < m_properties.size(); i++) {
            if (!m_properties[i].name.empty() && _wcsicmp(m_properties[i].name.c_str(), name) == 0) {
                *index = i;
                *mapping = interop::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
                return S_OK;
            }
        }
        return E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) override {
        *count = static_cast<UINT>(m_properties.size());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index, void** value) override {
        if (index >= m_properties.size()) return E_INVALIDARG;
        auto pv = m_properties[index].value.as<winrt::Windows::Foundation::IPropertyValue>();
        *value = winrt::detach_abi(pv);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, void** source) override {
        if (index >= m_sources.size()) return E_INVALIDARG;
        auto copy = m_sources[index];
        *source = winrt::detach_abi(copy);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) override {
        *count = static_cast<UINT>(m_sources.size());
        return S_OK;
    }

private:
    GUID m_clsid;
    winrt::hstring m_name;
    std::vector<Property> m_properties;
    std::vector<wge::IGraphicsEffectSource> m_sources;
};

// Frosted, livelier glass: Gaussian blur (animatable "Blur.BlurAmount"),
// then a saturation boost so colours glow through like iOS materials.
inline wge::IGraphicsEffect MakeGlassEffect(float blurAmount, float saturation) {
    namespace wf = winrt::Windows::Foundation;
    auto blur = winrt::make_self<D2DEffect>(interop::CLSID_GaussianBlur, L"Blur");
    blur->AddProperty(L"BlurAmount", wf::PropertyValue::CreateSingle(blurAmount));
    blur->AddProperty(L"", wf::PropertyValue::CreateUInt32(2));  // D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY
    blur->AddProperty(L"", wf::PropertyValue::CreateUInt32(1));  // D2D1_BORDER_MODE_HARD
    blur->AddSource(winrt::Windows::UI::Composition::CompositionEffectSourceParameter(L"source"));

    auto lively = winrt::make_self<D2DEffect>(interop::CLSID_Saturation, L"Lively");
    lively->AddProperty(L"Saturation", wf::PropertyValue::CreateSingle(saturation));
    lively->AddSource(blur.as<wge::IGraphicsEffectSource>());
    return lively.as<wge::IGraphicsEffect>();
}

}  // namespace ydesk
