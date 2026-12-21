#pragma once
#include "export.hpp"
#include <stdexcept>

namespace ml {
struct BoxImportError : std::runtime_error {
    explicit BoxImportError(const std::string& detail) : std::runtime_error("sing-box 导入失败，" + detail) {}
};

// Project an outbound configuration onto the client-owned proxy and routing model.
mx::Json importBox(const mx::Json& document);
} // namespace ml
