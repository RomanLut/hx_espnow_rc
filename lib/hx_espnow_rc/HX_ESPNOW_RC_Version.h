#pragma once

#include <stdint.h>

//Version of the whole project: all transmitters and receivers. It is defined only here. See /doc/releases.md
//"1.2.0", or "1.2.0-rc1" for a release candidate. Tag in git is the same with "v": v1.2.0
#define HXRC_VERSION "1.2.0"

//"1.2.0" - release
//"1.2.0-dev-gabc1234" - built before release 1.2.0 from commit abc1234
//"1.2.0-5-gabc1234" - built 5 commits after release 1.2.0
//"-dirty" at the end - sources were changed after the commit
//"1.2.0-source" - built without git
extern const char* HXRCGetVersion();

//0x00010200 for 1.2.0
extern uint32_t HXRCGetVersionNumber();
