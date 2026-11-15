// ReadStudioPreset (src/glass_studio.h) on a file shaped like Liquid Glass Studio's "Export Preset"
// output: {"version","timestamp","controls":{...}} with numbers, booleans, nested tint /
// shadowPosition objects, keys YDesk ignores (renderer, shape size), and out-of-range values.
#include "../src/glass_studio.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
std::wstring Write(char const* name, char const* text) {
    auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path, std::ios::binary) << text;
    return path.wstring();
}
}  // namespace

int wmain() {
    // A full export (values changed from Studio's defaults).
    auto full = Write("ydesk-studio-preset-test.json", R"({
  "version": "1.0.0",
  "timestamp": "2026-11-07T05:00:00.000Z",
  "controls": {
    "renderer": "webgl",
    "language": "zh-CN",
    "refThickness": 30.5,
    "refDistance": 0.03,
    "refFactor": 1.6,
    "refDispersion": 0,
    "refFresnelRange": 40,
    "refFresnelHardness": 10,
    "refFresnelFactor": 35,
    "glareRange": 25,
    "glareHardness": 15,
    "glareFactor": 70,
    "glareConvergence": 40,
    "glareOppositeFactor": 60,
    "glareAngle": -30,
    "blurRadius": 6,
    "blurEdge": false,
    "tint": { "r": 0, "b": 255, "g": 120, "a": 0.3 },
    "shadowExpand": 30,
    "shadowFactor": 20,
    "shadowPosition": { "x": 4, "y": -12 },
    "bgType": 1,
    "shapeWidth": 800,
    "shapeHeight": 72,
    "shapeRadius": 80,
    "shapeRoundness": 4.5,
    "mergeRate": 0.05,
    "showShape1": false
  }
})");
    ydesk::StudioPreset p;
    assert(ydesk::ReadStudioPreset(full, p));
    assert(p.loaded);
    assert(Near(p.refThickness, 30.5f) && Near(p.refDistance, 0.03f) && Near(p.refFactor, 1.6f) && Near(p.refDispersion, 0));
    assert(Near(p.refFresnelRange, 40) && Near(p.refFresnelHardness, 10) && Near(p.refFresnelFactor, 35));
    assert(Near(p.glareRange, 25) && Near(p.glareHardness, 15) && Near(p.glareFactor, 70) && Near(p.glareConvergence, 40));
    assert(Near(p.glareOppositeFactor, 60) && Near(p.glareAngle, -30));
    assert(Near(p.blurRadius, 6) && !p.blurEdge);
    assert(Near(p.tint[0], 0) && Near(p.tint[1], 120) && Near(p.tint[2], 255) && Near(p.tint[3], 0.3f));  // r, g, b, a (file order b before g)
    assert(Near(p.shadowExpand, 30) && Near(p.shadowFactor, 20) && Near(p.shadowPosition[0], 4) && Near(p.shadowPosition[1], -12));
    assert(Near(p.shapeRoundness, 4.5f));

    // A partial, hand-edited file: missing keys keep Studio's defaults; values beyond Studio's
    // sliders are clamped to them.
    auto partial = Write("ydesk-studio-preset-partial.json", R"({"version":"1.0.0","controls":{"refDistance":0.9,"refFactor":0.5,"shapeRoundness":12}})");
    ydesk::StudioPreset q;
    assert(ydesk::ReadStudioPreset(partial, q));
    assert(Near(q.refDistance, 0.2f) && Near(q.refFactor, 1.0f) && Near(q.shapeRoundness, 7.0f));
    assert(Near(q.refThickness, 20) && Near(q.refDispersion, 7) && q.blurEdge && Near(q.tint[3], 0) && Near(q.shadowPosition[1], -10));

    // Not a preset / not there: false, nothing changed.
    auto wrong = Write("ydesk-studio-preset-wrong.json", R"({"refThickness": 50})");
    ydesk::StudioPreset r;
    assert(!ydesk::ReadStudioPreset(wrong, r) && !r.loaded && Near(r.refThickness, 20));
    assert(!ydesk::ReadStudioPreset(L"Z:\\no\\such\\preset.json", r));

    // The rim's full bend, as the effect's input margin uses it (Studio's defaults at 150 %).
    ydesk::GlassStudioConstants c{};
    c.refr[1] = 1.4f;
    c.refr[2] = 0.05f;
    c.refr[3] = 7;
    c.frame[2] = 1.5f;
    float shift = ydesk::StudioMaxShiftPx(c);
    assert(shift > 69.3f * 1.5f && shift < 69.3f * 1.5f * 1.14f * 1.3f + 1);

    std::filesystem::remove(full);
    std::filesystem::remove(partial);
    std::filesystem::remove(wrong);
    std::puts("studio_preset_test: ok");
    return 0;
}
