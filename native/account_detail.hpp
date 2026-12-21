#pragma once
#include "account.hpp"

namespace account::detail {
struct Parsed : mx::Standard {
    std::vector<std::string> previewNames;
    mx::Json routing = mx::Json::object();
    mx::Json original = mx::Json::object();
    mx::Json nodeDns = mx::Json::object();
};
Parsed inspect(const mx::Json& document);
Result fetch(const std::wstring& base, const std::wstring& url, const Transport& transport);
} // namespace account::detail
