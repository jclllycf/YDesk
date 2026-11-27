// ===== YDesk: the tiles', sliders' and cards' shapes, for both styles (YDesk, macOS) =====
// (The colours here are placeholders: glass.cpp recognises them and gives each its style's colour.)
// Windows' own Quick Settings elements, only their look changed (user, 2026-11-06: "我还是想做成mac样式
// 的风格"; "所有原本的功能一个都不能少"; with macOS 26's Control Center: "整体的圆润度，柔和感，玻璃效果，立体感").
// macOS 26 has no panel behind its controls: Windows' card backgrounds and borders are all cleared,
// and every control gets YDesk's glass of its own (glass.cpp): capsules for the tiles, slider rows
// and footer buttons, a rounded module for the media card. "On" tiles are white glass with a
// coloured symbol (its colour taken from the background by glass.cpp); off tiles are clear glass.
// Visual states (`@CommonStates`) keep Windows' hover/pressed/checked logic.

// The YDesk glass and motion parts (glass.cpp), called from the engine.
void YDeskOnElementAdded(winrt::Windows::UI::Xaml::FrameworkElement const& element, PCWSTR type);
void YDeskUninitializeForCurrentThread();
void YDeskModInit();  // (Win+N at the top: glass.cpp)

#define YD_TILE_STATES(selector)                                                                         \
    ThemeTargetStyles{selector, {                                                                        \
        L"BorderThickness=0",                                                                            \
        L"Background@Normal:=<SolidColorBrush Color=\"Transparent\"/>",                                  \
        L"Background@PointerOver:=<SolidColorBrush Color=\"#16FFFFFF\"/>",                               \
        L"Background@Pressed:=<SolidColorBrush Color=\"#0AFFFFFF\"/>",                                   \
        L"Background@Disabled:=<SolidColorBrush Color=\"Transparent\"/>",                                \
        L"Background@Checked:=<SolidColorBrush Color=\"#EBFFFFFF\"/>",                                   \
        L"Background@CheckedPointerOver:=<SolidColorBrush Color=\"#FAFFFFFF\"/>",                        \
        L"Background@CheckedPressed:=<SolidColorBrush Color=\"#D2FFFFFF\"/>",                            \
        L"Background@CheckedDisabled:=<SolidColorBrush Color=\"#73FFFFFF\"/>",                           \
        L"Foreground@Normal:=<SolidColorBrush Color=\"#FFFFFFFF\"/>",                                    \
        L"Foreground@PointerOver:=<SolidColorBrush Color=\"#FFFFFFFF\"/>",                               \
        L"Foreground@Pressed:=<SolidColorBrush Color=\"#E6FFFFFF\"/>",                                   \
        L"Foreground@Checked:=<SolidColorBrush Color=\"#FF0A84FF\"/>",                                   \
        L"Foreground@CheckedPointerOver:=<SolidColorBrush Color=\"#FF0A84FF\"/>",                        \
        L"Foreground@CheckedPressed:=<SolidColorBrush Color=\"#FF0A84FF\"/>"}}

const Theme g_themeYDesk = {{
    // No panel behind the controls (macOS 26): the cards and their inner backgrounds are clear.
    ThemeTargetStyles{L"Grid#ControlCenterRegion", {
        L"Background:=<SolidColorBrush Color=\"#B026262A\"/>",
        L"CornerRadius=26",
        L"BorderThickness=0",
        L"Shadow:="}},
    ThemeTargetStyles{L"Border#RootGridBorder", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    ThemeTargetStyles{L"Grid#L1Grid > Windows.UI.Xaml.Controls.Border", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    ThemeTargetStyles{L"ControlCenter.MediaTransportControls#MediaTransportControls > Grid#MediaTransportControlsRegion", {
        L"Background:=<SolidColorBrush Color=\"#B026262A\"/>",
        L"BorderThickness=0",
        L"CornerRadius=26",
        L"Shadow:="}},
    ThemeTargetStyles{L"Grid#MediaTransportControlsRegion > Grid#MediaTransportControlsRoot", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0",
        L"Shadow:="}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Grid[AutomationProperties.LocalizedLandmarkType = Footer]", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    // Sub-pages (Wi-Fi list, Bluetooth, volume mixer...).
    ThemeTargetStyles{L"ContentPresenter#PageContent", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"Shadow:="}},
    ThemeTargetStyles{L"QuickActions.ControlCenter.AccessibleWindow#PageWindow > ContentPresenter > Grid#FullScreenPageRoot", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"CornerRadius=26",
        L"Shadow:="}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Grid#FullScreenPageRoot", {  // (the same, wherever the page is hosted)
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"CornerRadius=26"}},
    ThemeTargetStyles{L"NetworkUX.View.SettingsListViewItem > Windows.UI.Xaml.Controls.Primitives.ListViewItemPresenter#Root", {
        L"CornerRadius=14"}},
    // Tiles: clear glass capsules (glass.cpp), white glass when on.
    YD_TILE_STATES(L"ControlCenter.PaginatedToggleButton > Windows.UI.Xaml.Controls.ContentPresenter#ContentPresenter@CommonStates"),
    YD_TILE_STATES(L"QuickActions.AccessibleToggleButton > ContentPresenter#ContentPresenter@CommonStates"),
    // (The tiles' corners are set by glass.cpp: capsules, and one pill for a split tile. A rule
    // here keeps re-asserting its value and would undo the split tile's straight seam.)
    // Keyboard focus: not Windows' ring (around one half of a split tile it read as a seam down the
    // pill, user 00:44 "wifi中间明显有一道缝隙"); glass.cpp lights the whole pill instead.
    ThemeTargetStyles{L"ControlCenter.PaginatedToggleButton", {
        L"FocusVisualPrimaryThickness=0",
        L"FocusVisualSecondaryThickness=0",
        L"FocusVisualMargin=-2",
        L"FocusVisualPrimaryBrush:=<SolidColorBrush Color=\"#B3FFFFFF\"/>"}},
    // Sliders (macOS 26): a thin track, a white fill, a white pill for the knob.
    ThemeTargetStyles{L"Windows.UI.Xaml.Shapes.Rectangle#HorizontalTrackRect", {
        L"Height=6",
        L"RadiusX=3",
        L"RadiusY=3",
        L"Fill:=<SolidColorBrush Color=\"#40FFFFFF\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Shapes.Rectangle#HorizontalDecreaseRect", {
        L"Height=6",
        L"RadiusX=3",
        L"RadiusY=3",
        L"Fill:=<SolidColorBrush Color=\"#F5FFFFFF\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Primitives.Thumb#HorizontalThumb", {
        L"Width=38",  // (macOS 26: a wide capsule; YDesk's clear glass lies over it, glass.cpp Kind::Knob)
        L"Height=24"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Primitives.Thumb#HorizontalThumb > Windows.UI.Xaml.Controls.Border", {
        L"CornerRadius=12",
        L"BorderThickness=0.5",
        L"BorderBrush:=<SolidColorBrush Color=\"#26000000\"/>",
        L"Background:=<SolidColorBrush Color=\"#FAFFFFFF\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Primitives.Thumb#HorizontalThumb > Windows.UI.Xaml.Controls.Border > Windows.UI.Xaml.Shapes.Ellipse#SliderInnerThumb", {
        L"Visibility=1"}},  // (1 = Collapsed, as upstream's themes write it)
    // Now Playing: rounded artwork, light text.
    ThemeTargetStyles{L"Grid#AlbumTextAndArtContainer > Grid#ThumbnailImage", {
        L"CornerRadius=12"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.StackPanel#PrimaryAndSecondaryTextContainer > Windows.UI.Xaml.Controls.TextBlock#Title", {
        L"FontWeight=SemiBold"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.StackPanel#PrimaryAndSecondaryTextContainer > Windows.UI.Xaml.Controls.TextBlock#Subtitle", {
        L"Opacity=0.72"}},
    // Footer buttons (battery, edit, all settings): clear, on YDesk's glass pills.
    ThemeTargetStyles{L"Grid#FooterGrid > * > Windows.UI.Xaml.Controls.Button", {
        L"CornerRadius=20",
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    // Hovered: round, not a box (user, 01:30: "设置图标鼠标悬浮后周围还有矩形选框"), in the one soft
    // light grey every control here is selected with (as YDesk's Start).
    ThemeTargetStyles{L"Grid#FooterGrid > * > Windows.UI.Xaml.Controls.Button > Windows.UI.Xaml.Controls.ContentPresenter#ContentPresenter", {
        L"CornerRadius=20",
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    ThemeTargetStyles{L"Grid#FooterGrid > * > Windows.UI.Xaml.Controls.Button > Windows.UI.Xaml.Controls.ContentPresenter#ContentPresenter@CommonStates", {
        L"Background@Normal:=<SolidColorBrush Color=\"Transparent\"/>",
        L"Background@PointerOver:=<SolidColorBrush Color=\"#3AD6D6DA\"/>",
        L"Background@Pressed:=<SolidColorBrush Color=\"#26D6D6DA\"/>",
        L"BorderBrush@PointerOver:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderBrush@Pressed:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"Grid#FooterGrid > * > Windows.UI.Xaml.Controls.Button", {
        L"FocusVisualPrimaryThickness=0",
        L"FocusVisualSecondaryThickness=0"}},
    // Pages (Wi-Fi, Bluetooth, Cast, Project, sound...): their list rows and buttons selected in
    // the same soft light grey, round (user, 02:27: "全部统一风格").
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Primitives.ListViewItemPresenter", {
        L"CornerRadius=14",
        L"PointerOverBackground:=<SolidColorBrush Color=\"#3AD6D6DA\"/>",
        L"PressedBackground:=<SolidColorBrush Color=\"#26D6D6DA\"/>",
        L"SelectedBackground:=<SolidColorBrush Color=\"#30D6D6DA\"/>",
        L"SelectedPointerOverBackground:=<SolidColorBrush Color=\"#44D6D6DA\"/>",
        L"SelectedPressedBackground:=<SolidColorBrush Color=\"#26D6D6DA\"/>",
        // Keyboard focus on a row: the row presenter draws Windows' white-and-black ring itself from
        // these two brushes, whatever the row's own type (Win+P's rows are not plain ListViewItems,
        // so the ListViewItem rule below never reached them: user 11:00: win+p的选中框还是没有改善).
        L"FocusBorderBrush:=<SolidColorBrush Color=\"#8CFFFFFF\"/>",
        L"FocusSecondaryBorderBrush:=<SolidColorBrush Color=\"Transparent\"/>",
        // (11:25, Win+P still white-and-black: UI Automation shows a plain ListViewItem, whose
        // presenter draws the ring from its own FocusVisual* properties)
        L"FocusVisualPrimaryThickness=1.5",
        L"FocusVisualSecondaryThickness=0",
        L"FocusVisualPrimaryBrush:=<SolidColorBrush Color=\"#8CFFFFFF\"/>",
        L"FocusVisualSecondaryBrush:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button#FooterButton > Windows.UI.Xaml.Controls.ContentPresenter#ContentPresenter", {
        L"CornerRadius=18",
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>",
        L"BorderThickness=0"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button#FooterButton > Windows.UI.Xaml.Controls.ContentPresenter#ContentPresenter@CommonStates", {
        L"Background@Normal:=<SolidColorBrush Color=\"Transparent\"/>",
        L"Background@PointerOver:=<SolidColorBrush Color=\"#3AD6D6DA\"/>",
        L"Background@Pressed:=<SolidColorBrush Color=\"#26D6D6DA\"/>"}},
    // On/off switches (a page's header): on = the wallpaper's colour (the sliders' fill role,
    // glass.cpp recolours this placeholder), a white knob.
    ThemeTargetStyles{L"Windows.UI.Xaml.Shapes.Rectangle#SwitchKnobBounds", {
        L"Fill:=<SolidColorBrush Color=\"#F5FFFFFF\"/>",
        L"Stroke:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Shapes.Ellipse#SwitchKnobOn", {
        L"Fill:=<SolidColorBrush Color=\"#FFFFFFFF\"/>"}},
    // Keyboard focus on buttons and list rows (Win+K / Win+P pages open with it on the back button):
    // a thin soft light ring, not Windows' thick black-and-white box (user, 09:26: "黑白框太难看了").
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button", {
        L"FocusVisualPrimaryThickness=1.5",
        L"FocusVisualSecondaryThickness=0",
        L"FocusVisualMargin=-1",
        L"FocusVisualPrimaryBrush:=<SolidColorBrush Color=\"#8CFFFFFF\"/>"}},
    // Win+K / Win+P pages open with keyboard focus on their back button: its black-and-white box
    // stayed despite the general rule (user 10:20) — no system box on it; round, borderless.
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button#BackButton", {
        L"UseSystemFocusVisuals=False",
        L"BorderThickness=0",
        L"CornerRadius=18",
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Primitives.ToggleButton", {  // (Win+N's Do not disturb, 10:14)
        L"FocusVisualPrimaryThickness=1.5",
        L"FocusVisualSecondaryThickness=0",
        L"FocusVisualMargin=-1",
        L"FocusVisualPrimaryBrush:=<SolidColorBrush Color=\"#8CFFFFFF\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.ListViewItem", {
        L"FocusVisualPrimaryThickness=1.5",
        L"FocusVisualSecondaryThickness=0",
        L"FocusVisualPrimaryBrush:=<SolidColorBrush Color=\"#8CFFFFFF\"/>"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button > Windows.UI.Xaml.Controls.Grid#RootGrid", {
        L"CornerRadius=20"}},
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.Button > Windows.UI.Xaml.Controls.Grid#RootGrid@CommonStates", {
        L"Background@Normal:=<SolidColorBrush Color=\"Transparent\"/>",
        L"Background@PointerOver:=<SolidColorBrush Color=\"#3AD6D6DA\"/>",
        L"Background@Pressed:=<SolidColorBrush Color=\"#26D6D6DA\"/>"}},
    // Tooltips ("All settings"...) as the dock's hover label (user, 00:44: "悬浮时的黑色框标识也更改为
    // dock栏的鼠标悬浮显示样式"): a small translucent grey glass capsule, a light rim, white words.
    ThemeTargetStyles{L"Windows.UI.Xaml.Controls.ToolTip", {
        L"CornerRadius=14",
        L"Padding=12,4,12,5",
        L"BorderThickness=1",
        L"BorderBrush:=<LinearGradientBrush StartPoint=\"0.5,0\" EndPoint=\"0.5,1\"><GradientStop Color=\"#80FFFFFF\" Offset=\"0\"/><GradientStop Color=\"#26FFFFFF\" Offset=\"1\"/></LinearGradientBrush>",
        L"Background:=<LinearGradientBrush StartPoint=\"0.5,0\" EndPoint=\"0.5,1\"><GradientStop Color=\"#B38E9096\" Offset=\"0\"/><GradientStop Color=\"#B3767880\" Offset=\"1\"/></LinearGradientBrush>",
        L"Foreground:=<SolidColorBrush Color=\"#FFFFFFFF\"/>"}},
    // Notifications/calendar: native data/actions remain, YDesk owns the material.
    ThemeTargetStyles{L"Grid#NotificationCenterGrid", {
        L"Background:=<SolidColorBrush Color=\"#E82E2E34\"/>", L"CornerRadius=26", L"BorderThickness=0", L"Shadow:="}},  // readable until the external background is ready
    ThemeTargetStyles{L"Grid#CalendarCenterGrid", {
        L"Background:=<SolidColorBrush Color=\"#E82E2E34\"/>", L"CornerRadius=26", L"BorderThickness=0", L"Shadow:="}},  // readable until the external background is ready
    ThemeTargetStyles{L"ActionCenter.NotificationCenterPage", {L"Foreground:=<SolidColorBrush Color=\"#FFFFFFFF\"/>"}},
    ThemeTargetStyles{L"ActionCenter.NotificationListViewItem", {L"CornerRadius=16", L"Margin=6,3,6,3"}},
    // Each notification: a soft light platter on the glass (as Win+A's slider rows), not Windows'
    // own card material (user, 2026-11-07: "材质也不对").
    ThemeTargetStyles{L"ActionCenter.FlexibleToastView#FlexibleNormalToastView", {
        L"Background:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"Border#ToastBackgroundBorder", {
        L"Background:=<SolidColorBrush Color=\"#1FFFFFFF\"/>", L"BorderThickness=0", L"CornerRadius=16"}},
    ThemeTargetStyles{L"Border#ToastBackgroundBorder2", {
        L"Background:=<SolidColorBrush Color=\"#1FFFFFFF\"/>", L"BorderThickness=0", L"CornerRadius=16"}},
    ThemeTargetStyles{L"ActionCenter.FlexibleItemView", {L"CornerRadius=16"}},
    ThemeTargetStyles{L"ScrollViewer#ListContent", {L"Background:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"CalendarView", {L"Foreground:=<SolidColorBrush Color=\"#FFFFFFFF\"/>", L"Background:=<SolidColorBrush Color=\"Transparent\"/>"}},
    ThemeTargetStyles{L"CalendarViewDayItem", {L"CornerRadius=18"}},
    // The calendar header's collapse overlay (61 dips from above the clock) painted over the top of
    // the clock once the card went clear (user 09:26: "时间有一半被遮住了").
    ThemeTargetStyles{L"Border#CalendarHeaderMinimizedOverlay", {L"Background:=<SolidColorBrush Color=\"Transparent\"/>", L"Opacity=0"}},
    ThemeTargetStyles{L"Grid#NotificationCenterGrid > * > Button > ContentPresenter", {L"CornerRadius=16"}},
    ThemeTargetStyles{L"Grid#CalendarCenterGrid > * > Button > ContentPresenter", {L"CornerRadius=16"}},
}, {}, {
    // Switches: a white knob when on, in every state (their visual states take these resources).
    L"ToggleSwitchKnobFillOn=<SolidColorBrush Color=\"#FFFFFFFF\"/>",
    L"ToggleSwitchKnobFillOnPointerOver=<SolidColorBrush Color=\"#FFFFFFFF\"/>",
    L"ToggleSwitchKnobFillOnPressed=<SolidColorBrush Color=\"#F2FFFFFF\"/>",
    // Keyboard focus everywhere (Win+P's rows kept Windows' white-and-black box through the
    // per-control rules, user 11:15): the brushes Windows' focus rings are drawn from, a soft white
    // ring and no black one.
    L"SystemControlFocusVisualPrimaryBrush=<SolidColorBrush Color=\"#8CFFFFFF\"/>",
    L"SystemControlFocusVisualSecondaryBrush=<SolidColorBrush Color=\"Transparent\"/>",
    L"ListViewItemFocusBorderBrush=<SolidColorBrush Color=\"#8CFFFFFF\"/>",
    L"ListViewItemFocusSecondaryBorderBrush=<SolidColorBrush Color=\"Transparent\"/>",
    L"FocusStrokeColorOuter=#8CFFFFFF",
    L"FocusStrokeColorInner=Transparent",
}};

#undef YD_TILE_STATES
