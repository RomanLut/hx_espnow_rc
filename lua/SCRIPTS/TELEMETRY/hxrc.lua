-- Statistics of the link for hx_espnow_rc external module.
-- EdgeTX telemetry screen, made for Jumper T-Lite (128x64).
-- https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/lua_telemetry.md
--
-- The module sends 14 words of 32 bits once per second. They are described in
-- lib/hx_lua_telemetry/hx_lua_telemetry.h

local VERSION = 1
local WORDS = 14
local CRSF_TYPE = 0x48
local SPORT_PRIM_ID = 0x32
local SPORT_DATA_ID = 0x48A0

local MODE_ESPNOW = 1
local MODE_ELRS = 2

local PAGES = 3
local TIMEOUT = 300         -- 10 ms units
local WEAK_QUALITY = 50     -- %
local WEAK_SNR = 10         -- dB, ESP-NOW only: LoRa works with negative values

local ROW = math.floor(LCD_H / 8)
local COL_UP = math.floor(LCD_W * 9 / 16)
local COL_DOWN = LCD_W

local extract = bit32.extract

local page = 1
local pressed = false       -- UP or DOWN was pressed while this screen is open
local words = {}
local lastRun               -- time of the last run()
local openTime = 0
local dataTime              -- time of the last message, nil - nothing yet

-- true if RC controller uses CRSF, false - S.Port
local function isCrsf()
  return crossfireTelemetryPush ~= nil and crossfireTelemetryPush() ~= nil
end

local function popCrsf(now)
  local command, data = crossfireTelemetryPop()
  if command == nil then return false end
  -- destination, origin, words
  if command == CRSF_TYPE and #data >= 2 + WORDS * 4 then
    for i = 0, WORDS - 1 do
      local p = 3 + i * 4
      words[i] = data[p] * 16777216 + data[p + 1] * 65536 + data[p + 2] * 256 + data[p + 3]
    end
    dataTime = now
  end
  return true
end

local function popSport(now)
  local _, primId, dataId, value = sportTelemetryPop()
  if primId == nil then return false end
  local i = dataId - SPORT_DATA_ID
  if primId == SPORT_PRIM_ID and i >= 0 and i < WORDS then
    words[i] = value
    dataTime = now
  end
  return true
end

local function readData(crsf, now)
  -- The queue is shared with other scripts, so it is read only while this screen is open
  if lastRun == nil or now - lastRun > 100 then
    openTime = now
    dataTime = nil
    pressed = false
  end
  local isOld = dataTime == nil and openTime == now
  local pop = crsf and popCrsf or popSport
  for _ = 1, 40 do
    if not pop(now) then break end
  end
  if isOld then
    -- messages which were waiting since the screen was closed
    words = {}
    dataTime = nil
  end
  lastRun = now
end

local function haveAllWords()
  for i = 0, WORDS - 1 do
    if words[i] == nil then return false end
  end
  return true
end

local function high16(i) return extract(words[i], 16, 16) end
local function low16(i) return extract(words[i], 0, 16) end

local function text(x, row, s, flags)
  -- one empty line under the title
  lcd.drawText(x, row * ROW + (row > 0 and 1 or 0), s, flags or 0)
end

local function title(left, right, flags)
  lcd.drawFilledRectangle(0, 0, LCD_W, ROW)
  text(1, 0, left, INVERS)
  text(LCD_W, 0, page .. "/" .. PAGES, INVERS + RIGHT)
  text(LCD_W - 21, 0, right, INVERS + RIGHT + (flags or 0))
end

local function message(line1, line2)
  text(1, 3, line1)
  if line2 then text(1, 4, line2) end
end

local function line(row, name, up, down, upFlags, downFlags)
  text(1, row, name)
  text(COL_UP, row, up, RIGHT + (upFlags or 0))
  text(COL_DOWN, row, down, RIGHT + (downFlags or 0))
end

local function header()
  line(1, "", "UP", "DOWN")
end

local function percent(part, total)
  if total == 0 then return "-" end
  local tenths = math.floor(part / total * 1000 + 0.5)    -- integers have 32 bits in EdgeTX 2.11
  return math.floor(tenths / 10) .. "." .. tenths % 10
end

-- quality, rssi, noise, snr: texts and flags
local function signal(word, mode, connected)
  local quality = extract(word, 24, 8)
  local rssi = extract(word, 16, 8)
  local noise = extract(word, 8, 8)
  local snr = extract(word, 0, 8)
  if snr > 127 then snr = snr - 256 end
  local qualityFlags = connected and quality < WEAK_QUALITY and BLINK or 0
  local snrFlags = connected and rssi > 0 and mode == MODE_ESPNOW and snr < WEAK_SNR and BLINK or 0
  return tostring(quality), rssi > 0 and "-" .. rssi or "-", noise > 0 and "-" .. noise or "-",
    rssi > 0 and tostring(snr) or "-", qualityFlags, snrFlags
end

local function drawLink(mode, connected)
  local q1, r1, n1, s1, qf1, sf1 = signal(words[1], mode, connected)
  local q2, r2, n2, s2, qf2, sf2 = signal(words[2], mode, connected)
  header()
  line(2, "LQ %", q1, q2, qf1, qf2)
  line(3, "RSSI", r1, r2)
  line(4, "Noise", n1, n2)
  line(5, "SNR", s1, s2, sf1, sf2)
  if mode == MODE_ESPNOW then
    line(6, "Pkt/s", high16(3), high16(4))
    line(7, "Lost/s", low16(3), low16(4))
  else
    line(6, "Pkt/s", "-", "-")
    line(7, "Lost/s", "-", "-")
  end
end

local function drawPackets()
  header()
  line(2, "Total", words[5], words[7])
  line(3, "Lost", words[6], words[8])
  line(4, "Lost %", percent(words[6], words[5]), percent(words[8], words[7]))
  line(5, "Resent", "-", high16(9))
  line(6, "CRC err", "-", low16(9))
  line(7, "B/s", high16(10), low16(10))
end

local function drawMavlink(crsf, flags)
  if bit32.band(flags, 2) == 0 then
    message("Conversion is off:", crsf and "mavlink2crsf" or "mavlink2sport")
    return
  end
  local version = extract(flags, 2, 2)
  local function value(row, name, v)
    text(1, row, name)
    text(LCD_W, row, v, RIGHT)
  end
  value(1, "Stream", version > 0 and "MAVLink v" .. version or "none")
  value(2, "Msg/s", high16(13))
  value(3, "Received", words[11])
  value(4, "Converted", words[12])
  value(5, "Ignored", words[11] - words[12])
  value(6, "CRC errors", low16(13))
  value(7, "Output", crsf and "CRSF" or "S.Port")
end

local function draw(crsf, now)
  if dataTime == nil or now - dataTime > TIMEOUT or not haveAllWords() then
    if now - (dataTime or openTime) > TIMEOUT then
      title("HX RC", "NO DATA", BLINK)
      message("No data from module.", "Is telemetry on?")
    else
      title("HX RC", "")
      message("Waiting for data...")
    end
    return
  end

  local status = words[0]
  if extract(status, 24, 8) ~= VERSION then
    title("HX RC", "")
    message("Update the script or", "firmware of module.")
    return
  end

  local mode = extract(status, 16, 8)
  local profile = extract(status, 8, 8)
  local flags = extract(status, 0, 8)
  local connected = bit32.band(flags, 1) ~= 0

  local name = mode == MODE_ESPNOW and "ESPNOW" or mode == MODE_ELRS and "ELRS" or "HX RC"
  if profile < 255 then name = name .. " P" .. profile + 1 end

  if mode ~= MODE_ESPNOW and mode ~= MODE_ELRS then
    title(name, "")
    message("No statistics", "in this mode.")
    return
  end

  if connected then
    title(name, page == 1 and "LINK" or page == 2 and "PACKETS" or "MAVLINK")
  else
    title(name, "NO LINK", BLINK)
  end

  if page == 1 then
    drawLink(mode, connected)
  elseif mode ~= MODE_ESPNOW then
    message("ESP-NOW only")
  elseif page == 2 then
    drawPackets()
  else
    drawMavlink(crsf, flags)
  end
end

local function processKeys(event)
  if event == nil or event == 0 then return end
  if event == EVT_EXIT_BREAK then
    page = 1
    return
  end
  local step = 0
  if EVT_DOWN_BREAK then
    -- EdgeTX uses long UP and DOWN to open and change the screen, so the page is changed on release of a short press.
    -- EdgeTX 2.11 sends the release after a long press too, even if the key was pressed on another screen.
    if event == EVT_DOWN_FIRST or event == EVT_UP_FIRST then
      pressed = true
    elseif event == EVT_DOWN_LONG or event == EVT_UP_LONG then
      pressed = false
    elseif event == EVT_DOWN_BREAK or event == EVT_UP_BREAK then
      if pressed then step = event == EVT_DOWN_BREAK and 1 or -1 end
      pressed = false
    end
  elseif event == EVT_VIRTUAL_NEXT then     -- scroll wheel, or + and -
    step = 1
  elseif event == EVT_VIRTUAL_PREV then
    step = -1
  end
  page = (page - 1 + step) % PAGES + 1
end

local function run(event)
  local now = getTime()
  local crsf = isCrsf()
  readData(crsf, now)
  processKeys(event)
  lcd.clear()
  draw(crsf, now)
  return 0
end

return { run = run }
