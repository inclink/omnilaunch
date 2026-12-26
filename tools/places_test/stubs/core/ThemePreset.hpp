#pragma once
#include <string>
enum class ThemePresetSource { BuiltIn, InstalledPackage };
struct ThemePreset { std::string id, soundPreset, installPath; ThemePresetSource source = ThemePresetSource::BuiltIn; };
