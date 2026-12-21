#pragma once

// Only the authenticated LocalSystem service installs these filters. Persistent
// block filters survive a lost client, core, or service. The core and TUN permits
// are tied to a dynamic WFP session and disappear if the service dies.
#include <fwpmu.h>
#include <iphlpapi.h>
#include <sddl.h>
#include <array>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ml::networkGuard {
inline constexpr GUID sublayer{0xb3946009, 0xcb29, 0x44c5, {0xb2, 0x12, 0xd1, 0xc0, 0x17, 0x61, 0x5e, 0x3b}};
inline const std::array<GUID, 4> layers{FWPM_LAYER_ALE_AUTH_CONNECT_V4, FWPM_LAYER_ALE_AUTH_CONNECT_V6,
                                        FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6};

inline void check(DWORD result) {
    if (result != ERROR_SUCCESS)
        throw std::runtime_error("Windows 网络保护规则无法应用 (WFP " + std::to_string(result) + ")");
}
inline GUID key(size_t layer, unsigned kind) {
    GUID result = sublayer;
    result.Data4[7] = static_cast<BYTE>(0x40 + layer * 8 + kind);
    return result;
}
struct Engine {
    HANDLE handle{};
    explicit Engine(bool dynamic = false) {
        FWPM_SESSION0 session{};
        session.flags = dynamic ? FWPM_SESSION_FLAG_DYNAMIC : 0;
        check(FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, &session, &handle));
    }
    ~Engine() { FwpmEngineClose0(handle); }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
};
struct Transaction {
    HANDLE engine;
    bool committed = false;
    explicit Transaction(HANDLE value) : engine(value) { check(FwpmTransactionBegin0(engine, 0)); }
    ~Transaction() { if (!committed) FwpmTransactionAbort0(engine); }
    void commit() {
        check(FwpmTransactionCommit0(engine));
        committed = true;
    }
};
inline void remove(HANDLE engine, const GUID& id) {
    auto result = FwpmFilterDeleteByKey0(engine, &id);
    if (result != FWP_E_FILTER_NOT_FOUND)
        check(result);
}
inline void add(HANDLE engine, size_t layer, unsigned kind, UINT8 weight, FWP_ACTION_TYPE action,
                bool persistent, std::vector<FWPM_FILTER_CONDITION0> conditions = {}) {
    FWPM_FILTER0 f{};
    f.filterKey = key(layer, kind);
    f.displayData.name = const_cast<wchar_t*>(L"MaoLink 网络保护");
    f.layerKey = layers.at(layer);
    f.subLayerKey = sublayer;
    f.flags = (persistent ? FWPM_FILTER_FLAG_PERSISTENT : 0) |
              (action == FWP_ACTION_BLOCK ? FWPM_FILTER_FLAG_CLEAR_ACTION_RIGHT : 0);
    f.weight.type = FWP_UINT8;
    f.weight.uint8 = weight;
    f.action.type = action;
    f.numFilterConditions = static_cast<UINT32>(conditions.size());
    f.filterCondition = conditions.data();
    check(FwpmFilterAdd0(engine, &f, nullptr, nullptr));
}
inline FWPM_FILTER_CONDITION0 number(const GUID& key, FWP_DATA_TYPE type, UINT16 value) {
    FWPM_FILTER_CONDITION0 condition{};
    condition.fieldKey = key;
    condition.matchType = FWP_MATCH_EQUAL;
    condition.conditionValue.type = type;
    if (type == FWP_UINT8)
        condition.conditionValue.uint8 = static_cast<UINT8>(value);
    else
        condition.conditionValue.uint16 = value;
    return condition;
}
inline bool active() {
    Engine engine;
    for (size_t i = 0; i < layers.size(); ++i) {
        FWPM_FILTER0* filter = nullptr;
        auto id = key(i, 0);
        auto result = FwpmFilterGetByKey0(engine.handle, &id, &filter);
        if (result == ERROR_SUCCESS) {
            FwpmFreeMemory0(reinterpret_cast<void**>(&filter));
            return true;
        }
        if (result != FWP_E_FILTER_NOT_FOUND)
            check(result);
    }
    return false;
}
inline void installBlock() {
    Engine engine;
    Transaction transaction(engine.handle);
    FWPM_SUBLAYER0 sub{};
    sub.subLayerKey = sublayer;
    sub.displayData.name = const_cast<wchar_t*>(L"MaoLink 网络保护");
    sub.flags = FWPM_SUBLAYER_FLAG_PERSISTENT;
    sub.weight = 0xffff;
    auto result = FwpmSubLayerAdd0(engine.handle, &sub, nullptr);
    if (result != FWP_E_ALREADY_EXISTS)
        check(result);
    for (size_t i = 0; i < layers.size(); ++i) {
        for (unsigned kind = 0; kind < 3; ++kind)
            remove(engine.handle, key(i, kind));
        add(engine.handle, i, 0, 0, FWP_ACTION_BLOCK, true);
        FWPM_FILTER_CONDITION0 loop{};
        loop.fieldKey = FWPM_CONDITION_FLAGS;
        loop.matchType = FWP_MATCH_FLAGS_ALL_SET;
        loop.conditionValue.type = FWP_UINT32;
        loop.conditionValue.uint32 = FWP_CONDITION_FLAG_IS_LOOPBACK;
        add(engine.handle, i, 1, 15, FWP_ACTION_PERMIT, true, {loop});
        // Permit DHCP address renewal only, including the unicast reply. No
        // general LAN, DNS client, browser or physical-interface exception.
        const bool ipv6 = i % 2 != 0;
        add(engine.handle, i, 2, 15, FWP_ACTION_PERMIT, true,
            {number(FWPM_CONDITION_IP_PROTOCOL, FWP_UINT8, IPPROTO_UDP),
             number(FWPM_CONDITION_IP_LOCAL_PORT, FWP_UINT16, ipv6 ? 546 : 68),
             number(FWPM_CONDITION_IP_REMOTE_PORT, FWP_UINT16, ipv6 ? 547 : 67)});
    }
    transaction.commit();
}
inline void release() {
    Engine engine;
    Transaction transaction(engine.handle);
    for (size_t i = 0; i < layers.size(); ++i)
        for (unsigned kind = 0; kind < 3; ++kind)
            remove(engine.handle, key(i, kind));
    auto result = FwpmSubLayerDeleteByKey0(engine.handle, &sublayer);
    if (result != FWP_E_SUBLAYER_NOT_FOUND)
        check(result);
    transaction.commit();
}

class Lease {
    Engine engine{true};
    bool tunnel = false;
  public:
    explicit Lease(const std::filesystem::path& core) {
        installBlock();
        FWP_BYTE_BLOB* app = nullptr;
        check(FwpmGetAppIdFromFileName0(core.c_str(), &app));
        struct FreeApp { FWP_BYTE_BLOB* value; ~FreeApp() { FwpmFreeMemory0(reinterpret_cast<void**>(&value)); } } freeApp{app};
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0x1;;;SY)", SDDL_REVISION_1, &sd, nullptr))
            throw std::runtime_error("无法识别内核服务账号");
        std::unique_ptr<void, decltype(&LocalFree)> freeSd(sd, LocalFree);
        FWP_BYTE_BLOB user{GetSecurityDescriptorLength(sd), static_cast<UINT8*>(sd)};
        FWPM_FILTER_CONDITION0 appId{}, account{};
        appId.fieldKey = FWPM_CONDITION_ALE_APP_ID;
        appId.matchType = FWP_MATCH_EQUAL;
        appId.conditionValue.type = FWP_BYTE_BLOB_TYPE;
        appId.conditionValue.byteBlob = app;
        account.fieldKey = FWPM_CONDITION_ALE_USER_ID;
        account.matchType = FWP_MATCH_EQUAL;
        account.conditionValue.type = FWP_SECURITY_DESCRIPTOR_TYPE;
        account.conditionValue.sd = &user;
        Transaction transaction(engine.handle);
        for (size_t i = 0; i < layers.size(); ++i)
            add(engine.handle, i, 3, 15, FWP_ACTION_PERMIT, false, {appId, account});
        transaction.commit();
    }
    void permitTunnel() {
        if (tunnel)
            return;
        NET_LUID luid{};
        check(ConvertInterfaceAliasToLuid(L"MaoLink", &luid));
        if (luid.Info.IfType != IF_TYPE_PROP_VIRTUAL && luid.Info.IfType != IF_TYPE_TUNNEL)
            throw std::runtime_error("无法核对 MaoLink 虚拟网卡");
        Transaction transaction(engine.handle);
        for (size_t i = 0; i < layers.size(); ++i) {
            FWPM_FILTER_CONDITION0 condition{};
            condition.fieldKey = i < 2 ? FWPM_CONDITION_IP_NEXTHOP_INTERFACE : FWPM_CONDITION_IP_LOCAL_INTERFACE;
            condition.matchType = FWP_MATCH_EQUAL;
            condition.conditionValue.type = FWP_UINT64;
            condition.conditionValue.uint64 = &luid.Value;
            add(engine.handle, i, 4, 15, FWP_ACTION_PERMIT, false, {condition});
        }
        transaction.commit();
        tunnel = true;
    }
};
} // namespace ml::networkGuard
