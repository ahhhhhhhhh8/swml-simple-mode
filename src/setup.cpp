// Every address and offset in this mod is for one game build, so nothing is installed on any other.
#include "basic.h"
#include "game.h"
#include "sdk.h"

namespace {
bool setup()
{
    if (dedicated_server()) return true; // every part is for the game client, and the SDK skips them and says so
    if (game_build() == basic::kBuild) return true;
    mod_status("Off: needs Stormworks 1.15.33");
    return false;
}
ModSetup reg{&setup};
} // namespace
