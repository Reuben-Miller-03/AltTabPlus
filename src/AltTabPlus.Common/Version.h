#pragma once

// The app's version (SemVer), from the VERSION file at the repository root: Directory.Build.props
// reads it and passes the parts to the compiler. A release tags the commit v<VERSION>.
#ifndef ATP_VERSION_MAJOR
#define ATP_VERSION_MAJOR 0
#define ATP_VERSION_MINOR 0
#define ATP_VERSION_PATCH 0
#endif

#define ATP_VERSION_STRINGIFY2(x) #x
#define ATP_VERSION_STRINGIFY(x) ATP_VERSION_STRINGIFY2(x)

namespace AltTabPlus::Common
{
    inline constexpr int kVersionMajor    = ATP_VERSION_MAJOR;
    inline constexpr int kVersionMinor    = ATP_VERSION_MINOR;
    inline constexpr int kVersionPatch    = ATP_VERSION_PATCH;
    inline constexpr const char* kVersion = ATP_VERSION_STRINGIFY(ATP_VERSION_MAJOR) "." ATP_VERSION_STRINGIFY(
        ATP_VERSION_MINOR) "." ATP_VERSION_STRINGIFY(ATP_VERSION_PATCH);
}
