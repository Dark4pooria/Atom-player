// The two ways in which the engine can bring its picture to the screen.
#pragma once

namespace atom {

// Window: the engine draws in a child window of its own. Composition: into a swap chain that Atom Player shows itself.
enum class Drawing { Window, Composition };

}  // namespace atom
