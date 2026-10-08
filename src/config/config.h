#pragma once
#include "menu/menu.h"
#include <filesystem>

namespace config {

// %APPDATA%\vrc-lyrics (UI test build: vrc-lyrics-ui-test). Also holds the
// encrypted Bilibili login, which never goes into config.json.
std::filesystem::path DataDir();

// Load %APPDATA%\vrc-lyrics\config.json into the menu state.
// Missing or invalid file: state is left at defaults.
void Load(menu::State& s);

// Atomically write the current state to %APPDATA%\vrc-lyrics\config.json.
// Returns true on success.
bool Save(const menu::State& s);

}
