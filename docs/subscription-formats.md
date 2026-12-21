# 在 MaoLink 导入本地配置和订阅

打开「订阅」，点「本地文件」选取 `.yaml`、`.yml`、`.json`、`.txt` 或 `.conf`。也可以直接按 Ctrl+V，或点「链接或粘贴」再点「粘贴」，填入一份配置、一组节点链接或单行 HTTPS 订阅地址。检查内容后再提交，客户端会在下载前请你确认来源域名。手动导入无需登录。文件须为 UTF-8 文本，单次输入不超过 12 MB。

已连接时，新增订阅只会保存到列表，当前订阅和连接保持不变。若要改用新订阅，点「切换」并确认断开。未连接时，导入后自动选中新订阅。选中后可到「节点选择」核对节点和分组，在「连接概览」连接。

## 选择格式

| 手头的内容 | 可导入的内容与限制 |
| --- | --- |
| Clash / Mihomo YAML 或 JSON | 用 `proxies` 列出节点。支持 `proxy-groups`、`rules`、`sub-rules` 和带 `payload` 的 `inline` 提供器。Mihomo 支持手选、测速、回退、负载均衡组。依赖外部文件或远程提供器的配置需先由提供方整理成独立配置。 |
| sing-box JSON | 顶层使用 `outbounds`，至少包含一个可用代理节点。可带手选组和下文列出的路由。支持 JSON 注释，拒绝重复字段。 |
| 节点链接或其 Base64 文本 | 每行一个链接，支持 `anytls://`、`hysteria2://`、`hy2://`、`ss://`、`trojan://`、`vmess://`、`vless://`、`tuic://` 的基础参数。HTTP 和 SOCKS5 节点请用 YAML 或 JSON。链接列表没有原订阅的分组和规则。 |

扩展名只用于选择文件。把其他客户端的专用配置改成 `.conf` 也需要符合上表格式。配置中的监听端口、入站、控制器、日志路径和 DNS 服务器由 MaoLink 的本机设置决定。

## sing-box 的转换范围

- **节点**支持 `http`、`socks`（SOCKS5）、`shadowsocks`、`anytls`、`hysteria2`、`tuic`（v5）、`trojan`、`vmess`、`vless`。填写 `server` 和数字 `server_port`，并按协议提供认证参数。支持常用 TLS 选项，如 `server_name`、`alpn`。Trojan、VMess、VLESS 可使用基础 WebSocket（路径和 Host）或 gRPC（服务名）。
- **分组**将 `selector` 转为手选组，`default` 指定的成员排在首位。允许嵌套，所有引用都要指向已定义的唯一 `tag`，不能循环引用。无手选组时会生成一个。普通 `direct`、`block` 出站分别映射为直连、拒绝。阻断出站不能加入手选组。
- **路由**按 `route.rules` 原有顺序匹配。每条可用一个条件，支持 `domain`、`domain_suffix`、`domain_keyword`、`ip_cidr`、`source_ip_cidr`、`port`、`source_port`、`network`（TCP 或 UDP）、`process_name`、`process_path`。同一条件的多个值按“任一匹配”展开。可指定 `outbound` 或使用 `action: reject` 拒绝。目标 IP 规则不会主动发起 DNS 查询。未匹配流量按 `route.final` 处理，省略时默认走第一个出站。

**遇到无法等价转换的 sing-box 节点、分组或规则，整份导入会停止。** 常见情况包括 `urltest` 自动组、`detour` 代理链、REALITY、外部规则集、自定义 DNS 规则、带前导点的域名后缀、同一条规则组合多个条件或使用取反。请向提供方索取可独立使用的兼容配置，避免直接删除分流或阻断规则。

## 两份可直接导入的示例

两份示例都使用本机回环地址和假节点，无需账号。导入后应看到手选组 `Select` 和节点 `Demo`。示例仅用于检查导入，**不会提供可用的代理服务**。

### Clash / Mihomo · demo.yaml

```yaml
proxies:
  - { name: Demo, type: http, server: 127.0.0.1, port: 18081 }
proxy-groups:
  - { name: Select, type: select, proxies: [Demo] }
rules:
  - DOMAIN-SUFFIX,example.invalid,DIRECT
  - MATCH,Select
```

### sing-box · demo.json

```json
{
  "outbounds": [
    { "type": "selector", "tag": "Select", "outbounds": ["Demo"], "default": "Demo" },
    { "type": "http", "tag": "Demo", "server": "127.0.0.1", "server_port": 18081 },
    { "type": "direct", "tag": "local" }
  ],
  "route": {
    "rules": [
      { "domain_suffix": "example.invalid", "action": "route", "outbound": "local" }
    ],
    "final": "Select"
  }
}
```

## 常见问题

**为什么节点数量变少了？** Clash / Mihomo 列表和链接列表可能跳过参数不完整或暂不支持的记录。请查看「配置诊断」，检查协议、端口、认证信息和传输参数。单份配置最多支持 8192 个代理节点。

**为什么原来的规则没有生效？** 先确认使用「规则」模式。如已切换为单组，请断开连接后点击「恢复订阅规则」。使用带自动组、子规则或规则集的 Mihomo 配置时，请选用 Mihomo 内核运行。通过「导出配置」得到的节点快照使用独立手选组，原有分流请从源配置恢复。

**原文件改了，如何刷新？** 在「订阅」展开对应条目，点「更新」。本地文件会从原路径重读，粘贴导入需要再次粘贴，HTTPS 订阅还可以设置自动更新。更新失败会保留上次可用的配置。

订阅地址、链接和导出文件可能包含凭据。Base64 可以直接还原，请勿公开分享。
