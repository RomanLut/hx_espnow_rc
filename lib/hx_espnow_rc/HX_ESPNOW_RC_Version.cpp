#include <stdlib.h>

#include "HX_ESPNOW_RC_Version.h"

//added by /tools/version.py to this file only, so other files are not built again after each commit
#ifndef HXRC_VERSION_SUFFIX
#define HXRC_VERSION_SUFFIX "-source"
#endif

//=====================================================================
//=====================================================================
const char* HXRCGetVersion()
{
    return HXRC_VERSION HXRC_VERSION_SUFFIX;
}

//=====================================================================
//=====================================================================
uint32_t HXRCGetVersionNumber()
{
    const char* s = HXRC_VERSION;
    uint32_t result = 0;
    for ( int i = 0; i < 3; i++ )
    {
        char* end;
        result = ( result << 8 ) | ( strtoul( s, &end, 10 ) & 0xFF );
        s = *end == '.' ? end + 1 : end;
    }
    return result;
}
