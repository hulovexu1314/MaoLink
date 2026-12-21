#pragma once
#include <QCoreApplication>

// The desktop executable stays at the user's chosen location. Only resources
// and child programs use this root, which is fixed before any worker starts.
namespace ml::package {
#ifdef MAOLINK_STANDALONE
inline QString componentRoot;
inline bool hasSingBox = true;
inline QString root() { return componentRoot; }
#else
inline constexpr bool hasSingBox = true;
inline QString root() { return QCoreApplication::applicationDirPath(); }
#endif
} // namespace ml::package
