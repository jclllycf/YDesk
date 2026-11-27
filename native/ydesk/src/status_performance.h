#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <map>
#include <string>

namespace ydesk {

enum PerformanceMetric : unsigned { MonitorCpu = 1, MonitorMemory = 2, MonitorNetwork = 4 };

struct StatusPerformance {
    int cpu = -1, memory = -1;
    double upload = -1, download = -1;  // bits per second
    bool operator==(StatusPerformance const&) const = default;
};

inline std::wstring RateText(double rate) {
    if (rate < 0) return L"\x2014";
    wchar_t const* units[]{L"bps", L"Kbps", L"Mbps", L"Gbps", L"Tbps"};
    unsigned i = 0;
    for (; rate >= 999.95 && i + 1 < std::size(units); ++i) rate /= 1000;
    wchar_t text[32]{};
    swprintf(text, std::size(text), i ? L"%.1f %ls" : L"%.0f %ls", rate, units[i]);
    return text;
}

class PerformanceSampler {
public:
    StatusPerformance Read(unsigned wanted) {
        StatusPerformance result;
        if (wanted & MonitorCpu) result.cpu = Cpu();
        else m_cpuTime = 0;
        if (wanted & MonitorMemory) {
            MEMORYSTATUSEX memory{};
            memory.dwLength = sizeof(memory);
            if (GlobalMemoryStatusEx(&memory)) result.memory = static_cast<int>(memory.dwMemoryLoad);
        }
        if (wanted & MonitorNetwork) Network(result);
        else { m_interfaces.clear(); m_networkAt = 0; }
        return result;
    }

private:
    static uint64_t Ticks(FILETIME time) {
        return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    }

    int Cpu() {
        FILETIME idle{}, kernel{}, user{};
        if (!GetSystemTimes(&idle, &kernel, &user)) { m_cpuTime = 0; return -1; }
        auto total = Ticks(kernel) + Ticks(user), idleTime = Ticks(idle);
        int percent = -1;
        if (m_cpuTime && total > m_cpuTime && idleTime >= m_idleTime && idleTime - m_idleTime <= total - m_cpuTime)
            percent = static_cast<int>(std::lround(100.0 * (1.0 - static_cast<double>(idleTime - m_idleTime) / (total - m_cpuTime))));
        m_cpuTime = total;
        m_idleTime = idleTime;
        return percent;
    }

    struct Octets { uint64_t in, out; };

    void Network(StatusPerformance& result) {
        MIB_IF_TABLE2* table = nullptr;
        if (GetIfTable2(&table) != NO_ERROR) { m_interfaces.clear(); m_networkAt = 0; return; }
        struct Free { MIB_IF_TABLE2* table; ~Free() { FreeMibTable(table); } } free{table};
        std::map<uint64_t, Octets> hardware, software;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            auto const& row = table->Table[i];
            auto const& flags = row.InterfaceAndOperStatusFlags;
            if (row.OperStatus != IfOperStatusUp || flags.FilterInterface ||
                row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
            if (flags.HardwareInterface) hardware.emplace(row.InterfaceLuid.Value, Octets{row.InOctets, row.OutOctets});
            else if (row.Type == IF_TYPE_ETHERNET_CSMACD || row.Type == IF_TYPE_IEEE80211)
                software.emplace(row.InterfaceLuid.Value, Octets{row.InOctets, row.OutOctets});
        }
        // Prefer physical NICs so the same traffic through a VPN is counted once.
        auto& current = hardware.empty() ? software : hardware;
        auto now = GetTickCount64();
        auto elapsed = now - m_networkAt;
        if (m_networkAt && elapsed > 0 && elapsed <= 5000) {
            double received = 0, sent = 0;
            for (auto const& [id, value] : current) {
                auto previous = m_interfaces.find(id);
                if (previous == m_interfaces.end()) continue;
                if (value.in >= previous->second.in) received += static_cast<double>(value.in - previous->second.in);
                if (value.out >= previous->second.out) sent += static_cast<double>(value.out - previous->second.out);
            }
            result.download = received * 8000.0 / elapsed;
            result.upload = sent * 8000.0 / elapsed;
        }
        m_interfaces.swap(current);
        m_networkAt = now;
    }

    uint64_t m_cpuTime = 0, m_idleTime = 0, m_networkAt = 0;
    std::map<uint64_t, Octets> m_interfaces;
};

}  // namespace ydesk
