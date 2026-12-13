#pragma once

#include "cabbird/plugin_manifest.hpp"
#include <abc/plugin_compatibility.hpp>

namespace cabbird {

using abc::AvailablePluginVersion;
using abc::AvailableServiceVersion;
using abc::PluginCompatibilityContext;
using abc::PluginCompatibilityIssueCode;
using abc::PluginCompatibilityIssue;
using abc::PluginCompatibilityResult;
using abc::EvaluatePluginCompatibility;

}  // namespace cabbird
