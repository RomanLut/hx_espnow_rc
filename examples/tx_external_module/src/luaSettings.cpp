#include "luaSettings.h"
#include "luaMenu.h"
#include "radioInput.h"
#include "modeELRS.h"
#include "txProfileManager.h"
#include <SPIFFS.h>

static LuaMenu menu;
static bool ready;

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

//Keep the original file and in-memory profile intact until the new file is complete.
static bool saveProfile( int index, JsonDocument& profile )
{
    DynamicJsonDocument edited( JSON_BUFFER_SIZE );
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

static uint8_t statusFrame( HXCRSFPort& port, uint8_t origin, uint8_t* frame )
{
    static HXCRSFPort::Stats previous = {};
    HXCRSFPort::Stats stats = port.getStats();
    uint32_t received = stats.frames - previous.frames;
    uint32_t errors = stats.overflows - previous.overflows;
    previous = stats;
    uint8_t flags = menu.isELRS() ? ModeELRS::instance.luaStatus() : 0;
    uint8_t data[24] = { (uint8_t)min( errors, 255U ), (uint8_t)( received >> 8 ), (uint8_t)received, flags, 0 };
    if ( flags & 4 ) strcpy( (char*)data + 4, "Model mismatch" );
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
        menu.begin( *profile, index );
        port.setMenu( menu.count(), menu.isELRS() );
        ready = true;
    }

    HXCRSFRequest request;
    if ( !port.takeRequest( request ) ) return;
    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    if ( request.write && request.id == 0 && request.value == 0 )
    {
        port.setResponse( frame, statusFrame( port, request.origin, frame ) );
        return;
    }

    LuaMenu::Action action = menu.handle( request, millis(), channels->channelValue[4] < 1500 );
    bool restart = action != LuaMenu::NONE;
    if ( action == LuaMenu::START_WIFI && !configProfileValid() )
    {
        menu.finish( "Check profile 10" );
        restart = false;
    }
    else if ( action == LuaMenu::APPLY_CHANGES && !saveProfile( index, *profile ) )
    {
        menu.finish( "Save failed" );
        restart = false;
    }
    port.setResponse( frame, menu.entry( request, frame ) );
    if ( restart )
    {
        if ( action == LuaMenu::START_WIFI ) nextBoot = { WIFI_MAGIC, source };
        ModeBase::currentModeHandler->rebootToRequestedProfile();
    }
}
