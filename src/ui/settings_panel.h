#pragma once

#include "core/graphics_settings.h"

#include <string>

namespace Planets {

struct SettingsPanelResult {
    bool lodBiasChanged = false;
    bool vsyncChanged   = false;
    bool saved          = false;
};

class SettingsPanel {
public:
    SettingsPanel() = default;

    SettingsPanelResult Render(GraphicsSettings& settings,
                               const std::string& glRenderer,
                               bool isLowEndHardware,
                               const std::string& configPath = "settings.ini");

private:
    void MarkCustomIfModified(GraphicsSettings& settings, bool modified) const;
};

} // namespace Planets
