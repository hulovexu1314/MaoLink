#pragma once
#include <string_view>

namespace ml::images {
// Conservative compatibility budget for legacy drivers. Includes ".exe" and
// reserves one byte for NUL. Only the basename matters, not the parent path.
constexpr bool shortName(std::wstring_view name) {
    return name.size() > 4 && name.size() <= 15 && name.ends_with(L".exe") &&
           name.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.") ==
               std::wstring_view::npos;
}

inline constexpr auto desktop = L"MaoLink.exe";
inline constexpr auto service = L"MaoLinkSvc.exe";
inline constexpr auto mihomo = L"mihomo.exe";
inline constexpr auto concord = L"concord.exe";
static_assert(shortName(desktop) && shortName(service) && shortName(mihomo) && shortName(concord));
} // namespace ml::images
