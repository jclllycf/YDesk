#pragma once
#include "dock_pins.h"
#include "window_motion_anchor.h"
#include <iomanip>
#include <set>
#include <cmath>
#include <map>

namespace ydesk {
inline std::wstring WindowAppKey(AppEntry const& app) {
    return !app.appId.empty() ? L"app|" + Lower(app.appId) :
        L"exe|" + Lower(app.targetPath.empty() ? app.launchPath : app.targetPath);
}

class AppMaximizePreferences {
public:
    explicit AppMaximizePreferences(std::filesystem::path path = YDeskDataDir() / L"app-maximize.tsv")
        : m_path(std::move(path)) {
        std::ifstream file(m_path);
        std::string key;
        while (file >> std::quoted(key)) if (!key.empty()) m_cover.insert(Wide(key));
    }

    bool Empty() const { return m_cover.empty(); }
    bool CoversBars(std::wstring const& key) const { return m_cover.contains(key); }

    bool Set(std::wstring const& key, bool cover) {
        if (CoversBars(key) == cover) return true;
        auto updated = m_cover;
        if (cover) updated.insert(key);
        else updated.erase(key);
        auto temp = m_path;
        temp += L".tmp";
        std::ofstream file(temp, std::ios::trunc);
        if (!file) return false;
        for (auto const& item : updated) file << std::quoted(Utf8(item)) << '\n';
        file.close();
        if (!file || !MoveFileExW(temp.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING)) return false;
        m_cover.swap(updated);
        return true;
    }

private:
    std::filesystem::path m_path;
    std::set<std::wstring> m_cover;
};

struct WindowIdentity {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    bool operator==(WindowIdentity const&) const = default;
    static WindowIdentity Read(HWND h) { DWORD pid=0; GetWindowThreadProcessId(h,&pid); return {h,pid}; }
};

// Stable membership order survives EnumWindows' changing z-order.
class DockWindowCycle {
public:
    struct Choice { HWND target=nullptr; std::vector<HWND> minimize; };
    Choice Next(std::wstring const& key, std::vector<HWND> const& windows, HWND foreground) {
        auto& order=m_order[key];
        std::vector<WindowIdentity> live;
        for (HWND h:windows) if(IsWindow(h) && (IsWindowVisible(h)||IsIconic(h))) {
            auto identity=WindowIdentity::Read(h);
            if(std::find(live.begin(),live.end(),identity)==live.end()) live.push_back(identity);
        }
        std::erase_if(order,[&](auto const& id){return std::find(live.begin(),live.end(),id)==live.end();});
        for(auto const& id:live) if(std::find(order.begin(),order.end(),id)==order.end()) order.push_back(id);
        if(order.empty()) return {};
        HWND root=foreground?GetAncestor(foreground,GA_ROOTOWNER):nullptr;
        auto front=std::find_if(order.begin(),order.end(),[&](auto const& id){return !IsIconic(id.hwnd) && (id.hwnd==foreground||id.hwnd==root);});
        if(front==order.end()) {
            auto target = order.begin();
            if (std::ranges::all_of(order, [](auto const& id) { return IsIconic(id.hwnd); })) {
                auto primary = std::ranges::find_if(order, [](auto const& id) {
                    return (GetWindowLongPtrW(id.hwnd, GWL_EXSTYLE) & WS_EX_APPWINDOW) != 0;
                });
                if (primary != order.end()) target = primary;
            }
            return {ActivationWindow(target->hwnd), {}};
        }
        if(std::next(front)!=order.end()) return {ActivationWindow(std::next(front)->hwnd),{}};
        Choice result;
        for(auto const& id:order) result.minimize.push_back(id.hwnd);
        return result;
    }
private:
    std::map<std::wstring,std::vector<WindowIdentity>> m_order;
};

class WindowPlacementMemory {
public:
    struct Record {
        bool maximized=false;
        double x=0,y=0,w=0,h=0;
        std::wstring monitor;
        bool operator==(Record const&) const = default;
    };
    explicit WindowPlacementMemory(std::filesystem::path path=YDeskDataDir()/L"window-placement.tsv") : m_path(std::move(path)) {
        std::ifstream file(m_path); std::string key,monitor; Record r;
        while(file>>std::quoted(key)>>r.maximized>>r.x>>r.y>>r.w>>r.h>>std::quoted(monitor)) {
            if(!std::isfinite(r.x)||!std::isfinite(r.y)||!std::isfinite(r.w)||!std::isfinite(r.h)||r.w<=0||r.h<=0) continue;
            r.monitor=Wide(monitor); m_saved[Wide(key)]=r;
        }
    }
    static bool Eligible(HWND h) {
        auto style=GetWindowLongPtrW(h,GWL_STYLE), ex=GetWindowLongPtrW(h,GWL_EXSTYLE);
        if (!IsIconic(h) && !IsZoomed(h)) {
            MONITORINFO mi{sizeof(mi)}; RECT rect{};
            if(GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi) && GetWindowRect(h,&rect) &&
               rect.left<=mi.rcMonitor.left && rect.top<=mi.rcMonitor.top && rect.right>=mi.rcMonitor.right && rect.bottom>=mi.rcMonitor.bottom)
                return false; // Full-screen games/video keep their own geometry.
        }
        return IsWindow(h) && !GetWindow(h,GW_OWNER) && !KeepsOwnWindowGeometry(h) && (style&WS_CAPTION)==WS_CAPTION && (style&WS_THICKFRAME) &&
            !(ex&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE));
    }
    static RECT AvailableWork(HMONITOR monitor, RECT nativeWork) {
        HWND dock=FindWindowW(L"YDeskDock",nullptr);
        if(dock && MonitorFromWindow(dock,MONITOR_DEFAULTTONEAREST)==monitor) {
            LONG bottom=static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(dock,L"YDesk.NormalWindowBottom")));
            if(bottom>nativeWork.top && bottom<nativeWork.bottom) nativeWork.bottom=bottom;
        }
        return nativeWork;
    }
    // Preserve the application's native dimensions. Only an oversized window
    // is reduced, uniformly; fitting windows are never enlarged or reshaped.
    static RECT Fit(RECT work, RECT bounds, bool center=false) {
        LONG ww=std::max(1L,work.right-work.left), wh=std::max(1L,work.bottom-work.top);
        double nativeWidth=std::max(1.0,static_cast<double>(bounds.right)-bounds.left);
        double nativeHeight=std::max(1.0,static_cast<double>(bounds.bottom)-bounds.top);
        double scale=std::min({1.0,ww/nativeWidth,wh/nativeHeight});
        LONG w=std::clamp(static_cast<LONG>(std::lround(nativeWidth*scale)),1L,ww);
        LONG h=std::clamp(static_cast<LONG>(std::lround(nativeHeight*scale)),1L,wh);
        LONG x=center ? work.left+(ww-w)/2 : std::clamp(bounds.left,work.left,work.right-w);
        LONG y=center ? work.top+(wh-h)/2 : std::clamp(bounds.top,work.top,work.bottom-h);
        return {x,y,x+w,y+h};
    }
    void Observe(std::vector<AppEntry> const& apps) {
        std::set<HWND> live;
        for(auto const& app:apps) for(HWND h:app.windows) {
            if(!Eligible(h)) continue;
            live.insert(h);
            auto id=WindowIdentity::Read(h); auto key=WindowAppKey(app);
            auto found=m_known.find(h);
            if(found==m_known.end() || found->second.id!=id) {
                m_known[h]={id,key};
                if(m_started) ApplyNew(h,key);
                else if(!m_saved.contains(key)) Remember(h);
            }
        }
        std::erase_if(m_known,[&](auto const& entry){return !live.contains(entry.first);});
        m_started=true;
        Remember(GetForegroundWindow());
        Save();
    }
    void Remember(HWND h) {
        auto known=m_known.find(h);
        if(known==m_known.end() || !Eligible(h) || known->second.id!=WindowIdentity::Read(h) || GetTickCount64()<known->second.ignoreUntil) return;
        MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi);
        if(!GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi)) return;
        WINDOWPLACEMENT wp{sizeof(wp)};
        if(!GetWindowPlacement(h,&wp)) return;
        RECT rect{};
        if(IsIconic(h)||IsZoomed(h)) {
            rect=wp.rcNormalPosition;
            OffsetRect(&rect,mi.rcWork.left-mi.rcMonitor.left,mi.rcWork.top-mi.rcMonitor.top);
        } else if(!GetWindowRect(h,&rect)) return;
        RECT work=AvailableWork(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),mi.rcWork);
        double w=work.right-work.left, hgt=work.bottom-work.top;
        if(w<=0||hgt<=0||rect.right<=rect.left||rect.bottom<=rect.top) return;
        Record r{IsZoomed(h)!=FALSE || (IsIconic(h) && (wp.flags&WPF_RESTORETOMAXIMIZED)),
            (rect.left-work.left)/w,(rect.top-work.top)/hgt,(rect.right-rect.left)/w,(rect.bottom-rect.top)/hgt,mi.szDevice};
        auto it=m_saved.find(known->second.key);
        if(it==m_saved.end()||it->second!=r) {m_saved[known->second.key]=r;m_dirty=true;}
    }
    void FitExisting(HWND h) {
        if(!Eligible(h)||IsIconic(h)||IsZoomed(h)) return;
        MONITORINFO mi{sizeof(mi)}; RECT rect{};
        if(!GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi)||!GetWindowRect(h,&rect)) return;
        mi.rcWork=AvailableWork(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),mi.rcWork);
        if(rect.left>=mi.rcWork.left && rect.top>=mi.rcWork.top && rect.right<=mi.rcWork.right && rect.bottom<=mi.rcWork.bottom) return;
        auto fit=Fit(mi.rcWork,rect);
        SetWindowPos(h,nullptr,fit.left,fit.top,fit.right-fit.left,fit.bottom-fit.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
    }
    void Save() {
        if(!m_dirty) return;
        auto temp=m_path; temp+=L".tmp";
        std::ofstream file(temp,std::ios::trunc);
        if(!file) return;
        file<<std::setprecision(12);
        for(auto const& [key,r]:m_saved) file<<std::quoted(Utf8(key))<<' '<<r.maximized<<' '<<r.x<<' '<<r.y<<' '<<r.w<<' '<<r.h<<' '<<std::quoted(Utf8(r.monitor))<<'\n';
        file.close();
        if(file && MoveFileExW(temp.c_str(),m_path.c_str(),MOVEFILE_REPLACE_EXISTING)) m_dirty=false;
    }
    void ApplyNew(HWND h,std::wstring const& /*key*/) {
        if(!Eligible(h)||IsIconic(h)||IsZoomed(h)) return;
        // App-wide records cannot distinguish a main window from e.g. Steam
        // Friends, and old records can contain YDesk's synthetic dimensions.
        // Keep them as observations, never replay their size/maximize state on
        // another HWND. Windows retains same-HWND minimize/restore placement.
        HMONITOR monitor=MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)}; if(!GetMonitorInfoW(monitor,&mi)) return;
        RECT current{};
        if(!GetWindowRect(h,&current)) return;
        auto rect=Fit(AvailableWork(monitor,mi.rcWork),current,true);
        if(EqualRect(&current,&rect)) return;
        SetWindowPos(h,nullptr,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
        if(auto it=m_known.find(h);it!=m_known.end()) it->second.ignoreUntil=GetTickCount64()+600;
    }
private:
    struct Known {WindowIdentity id;std::wstring key;ULONGLONG ignoreUntil=0;};
    std::map<HWND,Known> m_known;
    std::map<std::wstring,Record> m_saved;
    std::filesystem::path m_path;
    bool m_started=false,m_dirty=false;
};
}
