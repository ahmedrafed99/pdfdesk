// The classic typewriter as something extra: whether it is here, and fetching it when asked.
// The only part of the app that uses the network, and only after "Get" is pressed.
#pragma once
#include "util.h"

namespace tw {

enum class Fetch { Idle, Running, Offline, Damaged, NotSaved };      // the last three: how it failed

bool classicInstalled();
std::wstring classicFolder();           // its pictures, ending in a backslash
void fetchClassic(HWND notify, UINT message);      // in the background; "message" is posted on every step
Fetch fetchState();
int fetchPercent();

}
