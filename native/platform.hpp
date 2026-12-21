#pragma once
#include <nlohmann/json.hpp>
#include <QStringList>
#include <QMap>
namespace local {
using Json = nlohmann::json;
QString dataDir();
void write(const QString& path, const Json& data);
Json read(const QString& path);
enum class ProxyStart { Manual, Recovery, Login };
void enableProxy(int port, ProxyStart start = ProxyStart::Manual);
bool restoreProxy(bool prepareLogin = false);
QStringList keywords(const QString& input);
bool excluded(const QStringList& terms, const QString& name);
QString best(const QStringList& names, const QMap<QString, int>& delays, const QString& current);
} // namespace local
