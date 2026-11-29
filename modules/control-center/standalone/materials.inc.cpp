// The glass materials of Win+N's panel, each its own function and none inside another (Build-ControlCenterStandalone.ps1
// puts this before the piece creation). The material is YDesk's choice ([skin] notificationmaterial, in the backdrop
// picture's header, see snapshot_early.inc.cpp); more materials are added here as further functions and one more case in
// NotificationMaterialStyle.
//
//  0 "jelly": YDesk's own glass, the panels' and the dock's (status_panels.h, liquid_glass.h): clear, bent edge, light rim,
//    no blur over the whole card (frost only under words is the text frost's job).
//  1 "frosted": the first look of the glass inside the panel (a frosted panel glass, blur 3). Kept for later; not used by default.
namespace notification_material {
// [glass] material=jelly_volumetric (果冻玻璃 · 立体, Settings): the former readable panel jelly; otherwise
// 果冻玻璃 · 清澈 below. Read from the settings copy YDesk keeps in this host's temp folder, at each glass made.
inline bool VolumetricJelly() {
    wchar_t value[32]{};
    GetPrivateProfileStringW(L"glass", L"material", L"jelly_clear", value, 32, ydesk::SettingsPath().c_str());
    return !wcscmp(value, L"jelly_volumetric");
}
inline ydesk::LiquidStyle Jelly(float radius) {
    if (VolumetricJelly()) {
        ydesk::LiquidStyle style = ydesk::PanelStyle(radius);  // (the frozen engine's readable panel glass)
        style.blur = 0.6f;
        return style;
    }
    // The global compact jelly (user, 2026-11-29), as the Dock and Win+A's main card: compact role,
    // lens 1.4, the Dock's near-white highlight compression, the panel's radius.
    ydesk::LiquidStyle style{};
    style.role = ydesk::GlassRole::Compact;
    style.radius = radius;
    style.lens = 1.4f;
    style.highlightKnee = 0.73f;
    style.highlightSlope = 0.32f;
    return style;
}
inline ydesk::LiquidStyle Frosted(float radius) {
    ydesk::LiquidStyle style = ydesk::PanelStyle(radius);
    style.blur = 3.0f;
    return style;
}
}  // namespace notification_material

static ydesk::LiquidStyle NotificationMaterialStyle(int material, float radius) {
    switch (material) {
        case 1: return notification_material::Frosted(radius);
        default: return notification_material::Jelly(radius);
    }
}
