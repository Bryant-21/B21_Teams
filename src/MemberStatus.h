#pragma once

#include <string>
#include <utility>
#include <vector>

namespace RE { class Actor; }

namespace b21teams::memberstatus {
using Lines = std::vector<std::pair<std::string, std::string>>;

// Game thread only. The Pip-Boy reads a copy from its UI thread.
Lines Snapshot(RE::Actor& actor);
}
