// The glass materials of Win+N's panel, each its own function and none inside another (Build-ControlCenterStandalone.ps1
// puts this before the piece creation). The material is YDesk's choice ([skin] notificationmaterial, in the backdrop
// picture's header, see snapshot_early.inc.cpp); more materials are added here as further functions and one more case in
// NotificationMaterialStyle.
//
//  0 "jelly": YDesk's own glass, the panels' and the dock's (status_panels.h, liquid_glass.h): clear, bent edge, light rim,
//    no blur over the whole card (frost only under words is the text frost's job).
//  1 "frosted": the first look of the glass inside the panel (a frosted panel glass, blur 3). Kept for later; not used by default.
namespace notification_material {
inline ydesk::LiquidStyle Jelly(float radius) {
    ydesk::LiquidStyle style = ydesk::PanelStyle(radius);
    style.blur = 0.6f;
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
