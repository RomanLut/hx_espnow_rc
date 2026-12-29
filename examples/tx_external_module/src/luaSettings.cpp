#include "luaSettings.h"
#include "luaMenu.h"
#include "radioInput.h"
#include "modeELRS.h"
#include "txProfileManager.h"
#include <SPIFFS.h>

static LuaMenu menu;
static bool ready;
static int menuIndex = -1;

//Only Enable WiFi overrides CH16, for one software restart.
struct WifiRequest { uint32_t magic; int source; };
static const uint32_t WIFI_MAGIC = 0x48585746;
RTC_NOINIT_ATTR static WifiRequest nextBoot;

static void profilePath( char* path, int index )
{
    sprintf( path, "/profile%d.json", index + 1 );
}

static bool configProfileValid()
{
    char path[24];
    profilePath( path, CONFIG_PROFILE_INDEX );
    File file = SPIFFS.open( path );
    if ( !file || file.isDirectory() ) return true; //built-in configuration profile
    StaticJsonDocument<64> filter;
    filter["transmitter_mode"] = true;
    StaticJsonDocument<256> result;
    if ( deserializeJson( result, file, DeserializationOption::Filter( filter ) ) ) return false;
    return result["transmitter_mode"] == "CONFIG";
}

void initLuaSettings()
{
    if ( esp_reset_reason() != ESP_RST_SW ) nextBoot.magic = 0;
    for ( int i = 0; i <= CONFIG_PROFILE_INDEX; i++ )
    {
        char path[24], backup[32];
        profilePath( path, i );
        sprintf( backup, "/hxrc-lua%d.bak", i + 1 );
        //Recover if power was lost between the two renames.
        if ( !SPIFFS.exists( path ) && SPIFFS.exists( backup ) ) SPIFFS.rename( backup, path );
    }
}

//Keep the original file intact until the new file is complete.
static bool writeProfile( int index, JsonDocument& profile )
{
    //There is not much free memory in ELRS mode: do not allocate the full JSON_BUFFER_SIZE.
    DynamicJsonDocument edited( profile.memoryUsage() + 512 );
    if ( !edited.set( profile ) ) return false;
    menu.update( edited );
    size_t size = measureJson( edited );
    if ( edited.overflowed() || size > 8192 ) return false;
    String contents;
    if ( !contents.reserve( size ) || serializeJson( edited, contents ) != size ) return false;
    char path[24], backup[32];
    profilePath( path, index );
    sprintf( backup, "/hxrc-lua%d.bak", index + 1 );
    const char* temp = "/hxrc-lua.tmp";
    File file = SPIFFS.open( temp, FILE_WRITE );
    if ( !file ) return false;
    size_t written = file.print( contents );
    file.close();
    File check = SPIFFS.open( temp );
    bool complete = written == size && check && check.size() == size;
    check.close();
    if ( !complete )
    {
        SPIFFS.remove( temp );
        return false;
    }
    if ( SPIFFS.exists( backup ) && !SPIFFS.remove( backup ) ) return false;
    if ( !SPIFFS.rename( path, backup ) ) return false;
    if ( !SPIFFS.rename( temp, path ) )
    {
        SPIFFS.rename( backup, path );
        return false;
    }
    SPIFFS.remove( backup );
    return true;
}

static bool saveProfile( int index, JsonDocument& profile )
{
    if ( !menu.edited() ) return true;
    bool success = writeProfile( index, profile );
    if ( success ) menu.update( profile );
    menu.onSaved( success );
    return success;
}

static uint8_t statusFrame( HXCRSFPort& port, uint8_t origin, uint8_t* frame, bool disarmed )
{
    static HXCRSFPort::Stats previous = {};
    HXCRSFPort::Stats stats = port.getStats();
    uint32_t received = stats.frames - previous.frames;
    uint32_t errors = stats.overflows - previous.overflows;
    previous = stats;
    uint8_t flags = menu.isELRS() ? ModeELRS::instance.luaStatus() : 0;
    uint8_t data[24] = { (uint8_t)min( errors, 255U ), (uint8_t)( received >> 8 ), (uint8_t)received, flags, 0 };
    const char* warning = "";
    if ( menu.failed() ) warning = "Save failed";
    else if ( menu.edited() && !disarmed ) warning = "Lower CH5 to save";
    else if ( flags & 4 ) warning = "Model mismatch";
    //The script shows the text if any flag above bit 1 is set.
    if ( warning[0] && !( flags & 4 ) ) data[3] |= 8;
    strcpy( (char*)data + 4, warning );
    return HXCRSFBuildResponse( frame, CRSF_FRAMETYPE_ELRS_STATUS, origin, data, 5 + strlen( (char*)data + 4 ) );
}

void processLuaSettings( RadioInput& input )
{
    HXCRSFPort& port = input.getCRSFPort();
    const HXChannels* channels = input.getChannels();
    if ( input.getProtocol() != RadioInput::PROTOCOL_CRSF || channels->isFailsafe )
    {
        if ( ready ) port.setMenu( 0, false );
        ready = false;
        return;
    }

    int source = ModeBase::getProfileIndexFromChannelValue( channels->channelValue[15] );
    if ( nextBoot.magic == WIFI_MAGIC )
    {
        if ( source == nextBoot.source ) ModeBase::enterConfigUntilCH16Changes( source );
        nextBoot.magic = 0;
    }

    TXProfileManager& manager = TXProfileManager::instance;
    JsonDocument* profile = manager.getCurrentProfile();
    if ( !profile ) return; //wait for stable CH16
    int index = manager.getCurrentProfileIndex();
    if ( !ready )
    {
        //Keep the edits which are not saved yet if CRSF was lost for a while.
        if ( menuIndex != index ) menu.begin( *profile, index );
        menuIndex = index;
        port.setMenu( menu.count(), menu.isELRS() );
        ready = true;
    }

    const bool disarmed = channels->channelValue[4] < 1500;
    HXCRSFRequest request;
    if ( !port.takeRequest( request ) )
    {
        if ( !ModeELRS::instance.isApplying() && menu.needsSave( millis(), disarmed ) && saveProfile( index, *profile ) )
        {
            ModeELRS::instance.applySettings( profile );
        }
        return;
    }
    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    if ( request.write && request.id == 0 && request.value == 0 )
    {
        port.setResponse( frame, statusFrame( port, request.origin, frame, disarmed ) );
        return;
    }

    bool restart = menu.handle( request, millis(), disarmed );
    if ( restart && !configProfileValid() )
    {
        menu.finish( "Check profile 10" );
        restart = false;
    }
    else if ( restart && !saveProfile( index, *profile ) )
    {
        menu.finish( "Save failed" );
        restart = false;
    }
    port.setResponse( frame, menu.entry( request, frame ) );
    if ( restart )
    {
        nextBoot = { WIFI_MAGIC, source };
        ModeBase::currentModeHandler->rebootToRequestedProfile();
    }
}
