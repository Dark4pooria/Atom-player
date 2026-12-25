// ATOM_TEST=bare,solid,engine-window: for the tests of the look. Each word only chooses between ways that are built in anyway.
#pragma once
#include <string_view>

namespace atom {

// bare: no bars and signs over the picture. solid: no blur. engine-window: the engine draws in a window of its own.
bool testSwitch(std::string_view word);         // any other word means nothing, whether it is asked for or set

}  // namespace atom
