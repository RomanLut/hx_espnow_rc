-- Test of the telemetry script on PC. EdgeTX 2.10 has Lua 5.2, EdgeTX 2.11 has Lua 5.3.
-- lua5.2 lua/test/hxrc_test.lua    (from the root of the repository)

local failed, passed = 0, 0
local function check(condition, name)
  if condition then passed = passed + 1 else failed = failed + 1; print("FAILED: " .. name) end
end

LCD_W, LCD_H = 128, 64
INVERS, BLINK, RIGHT = 1, 2, 4
EVT_UP_BREAK, EVT_DOWN_BREAK, EVT_EXIT_BREAK = 11, 12, 13
EVT_UP_FIRST, EVT_DOWN_FIRST, EVT_UP_LONG, EVT_DOWN_LONG = 21, 22, 31, 32

local now, crsf, queue, drawn = 1000, true, {}, {}
function getTime() return now end
function crossfireTelemetryPush() if crsf then return true end end
function crossfireTelemetryPop()
  assert(crsf, "wrong protocol")
  local m = table.remove(queue, 1)
  if m then return m[1], m[2] end
end
function sportTelemetryPop()
  assert(not crsf, "wrong protocol")
  local m = table.remove(queue, 1)
  if m then return 0x18, m[1], m[2], m[3] end
end
lcd = {
  clear = function() drawn = {} end,
  drawFilledRectangle = function() end,
  drawText = function(x, y, s, flags)
    assert(y >= 0 and y <= LCD_H - 7 and x >= 0 and x <= LCD_W, "out of the screen")
    drawn[#drawn + 1] = { math.floor(y / 8), tostring(s), flags or 0 }
  end
}

-- texts of a row
local function row(n)
  local t = {}
  for _, d in ipairs(drawn) do if d[1] == n and d[2] ~= "" then t[#t + 1] = d[2] end end
  return table.concat(t, "|")
end
local function blinks(n)
  for _, d in ipairs(drawn) do if d[1] == n and bit32.band(d[3], BLINK) ~= 0 then return true end end
  return false
end

-- the same values as in lib/hx_lua_telemetry/test
local function sample()
  return { [0] = 0x0101020B, 0x62435F1C, 0x5E475DFB, 49 * 65536 + 1, 47 * 65536 + 3, 18250, 212, 70000, 385,
    41 * 65536 + 7, 120 * 65536 + 5400, 15230, 9870, 42 * 65536 + 3 }
end
local function send(w)
  if crsf then
    local data = { 0xEA, 0xEE }
    for i = 0, 13 do
      for shift = 24, 0, -8 do data[#data + 1] = bit32.extract(w[i], shift, 8) end
    end
    queue[#queue + 1] = { 0x48, data }
  else
    for i = 0, 13 do queue[#queue + 1] = { 0x32, 0x48A0 + i, w[i] } end
  end
end

local script
local function start(isCrsf)
  crsf, queue = isCrsf, {}
  script = dofile("lua/SCRIPTS/TELEMETRY/hxrc.lua")
end
local function run(event) now = now + 5; check(script.run(event or 0) == 0, "result") end
local function press(event) run(event + 10); run(event) end

for _, protocol in ipairs({ true, false }) do
  start(protocol)
  run()
  check(row(3) == "Waiting for data...", "waiting")
  send(sample())
  run()
  check(row(0) == "ESPNOW P3|1/3|LINK", "title: " .. row(0))
  check(row(1) == "UP|DOWN", "header")
  check(row(2) == "LQ %|98|94", "quality: " .. row(2))
  check(row(3) == "RSSI|-67|-71", "rssi: " .. row(3))
  check(row(4) == "Noise|-95|-93", "noise: " .. row(4))
  check(row(5) == "SNR|28|-5" and blinks(5), "snr: " .. row(5))
  check(row(6) == "Pkt/s|49|47", "rate: " .. row(6))
  check(row(7) == "Lost/s|1|3" and not blinks(2), "lost: " .. row(7))

  press(EVT_DOWN_BREAK)
  check(row(0) == "ESPNOW P3|2/3|PACKETS", "title 2")
  check(row(2) == "Total|18250|70000", "total: " .. row(2))
  check(row(3) == "Lost|212|385", "total lost")
  check(row(4) == "Lost %|1.2|0.6", "percent: " .. row(4))
  check(row(5) == "Resent|-|41", "resent")
  check(row(6) == "CRC err|-|7", "crc")
  check(row(7) == "B/s|120|5400", "speed")

  press(EVT_DOWN_BREAK)
  check(row(0) == "ESPNOW P3|3/3|MAVLINK", "title 3")
  check(row(1) == "Stream|MAVLink v2", "stream")
  check(row(2) == "Msg/s|42", "messages")
  check(row(3) == "Received|15230", "received")
  check(row(4) == "Converted|9870", "converted")
  check(row(5) == "Ignored|5360", "ignored")
  check(row(6) == "CRC errors|3", "mavlink crc")
  check(row(7) == "Output|" .. (protocol and "CRSF" or "S.Port"), "output")

  press(EVT_DOWN_BREAK); check(row(0):find("1/3"), "3 -> 1")
  press(EVT_UP_BREAK); check(row(0):find("3/3"), "1 -> 3")
  press(EVT_UP_BREAK); check(row(0):find("2/3"), "3 -> 2")
  run(EVT_EXIT_BREAK); check(row(0):find("1/3"), "exit")

  -- long press: release does not change the page
  run(EVT_DOWN_FIRST); run(EVT_DOWN_LONG); run(EVT_DOWN_BREAK); check(row(0):find("1/3"), "long press")
  -- the key was pressed on the previous screen
  now = now + 1000
  run(); send(sample()); run(EVT_DOWN_BREAK); check(row(0):find("1/3"), "release after opening")
  press(EVT_DOWN_BREAK); check(row(0):find("2/3"), "short press after opening"); run(EVT_EXIT_BREAK)

  -- the module does not send
  for _ = 1, 70 do run() end
  check(row(0):find("NO DATA") and blinks(0), "no data")

  -- old messages are not shown after the screen is opened again
  send(sample())
  now = now + 1000
  run()
  check(row(3) == "Waiting for data...", "old messages")
  local w = sample()
  w[0] = 0x0101020A
  w[1], w[5], w[6] = 0, 0, 0
  send(w)
  run()
  check(row(0) == "ESPNOW P3|1/3|NO LINK" and blinks(0), "no link: " .. row(0))
  check(row(2) == "LQ %|0|94" and not blinks(2), "quality without link")
  check(row(3) == "RSSI|-|-71" and row(5) == "SNR|-|-5", "ESP8266 receiver")
  press(EVT_DOWN_BREAK)
  check(row(4) == "Lost %|-|0.6", "no packets")

  -- conversion is off
  w[0] = 0x01010201
  send(w)
  press(EVT_DOWN_BREAK)
  check(row(4) == (protocol and "mavlink2crsf" or "mavlink2sport"), "conversion off")

  -- ExpressLRS
  w = sample()
  w[0] = 0x01020701
  w[1] = 0x64320000 + 256 - 7
  send(w)
  run(EVT_EXIT_BREAK)
  check(row(0) == "ELRS P8|1/3|LINK", "ELRS title: " .. row(0))
  check(row(4) == "Noise|-|-93" and row(5) == "SNR|-7|-5" and not blinks(5), "ELRS snr")
  check(row(6) == "Pkt/s|-|-", "ELRS rate")
  press(EVT_DOWN_BREAK)
  check(row(3) == "ESP-NOW only", "ELRS page 2")

  w[0] = 0x0100FF00
  send(w)
  run()
  check(row(0):find("HX RC") and row(3) == "No statistics", "other mode")

  w[0] = 0x02010201
  send(w)
  run()
  check(row(3) == "Update the script or", "version")
end

-- radio with a scroll wheel, integers bigger than 2^31 / 1000
do
  local down, up = EVT_DOWN_BREAK, EVT_UP_BREAK
  EVT_DOWN_BREAK, EVT_UP_BREAK, EVT_VIRTUAL_NEXT, EVT_VIRTUAL_PREV = nil, nil, 41, 42
  start(true)
  run()
  local w = sample()
  w[5], w[6] = 10000000, 5000000
  send(w)
  run(41); check(row(0):find("2/3"), "wheel")
  check(row(4) == "Lost %|50.0|0.6", "big numbers: " .. row(4))
  run(42); check(row(0):find("1/3"), "wheel back")
  EVT_DOWN_BREAK, EVT_UP_BREAK = down, up
end

-- messages of other scripts are ignored
start(true)
run()
queue = { { 0x29, { 0xEA, 0xEE, 1 } }, { 0x48, { 0xEA, 0xEE, 1 } } }
run()
check(row(3) == "Waiting for data..." and #queue == 0, "other CRSF messages")
start(false)
run()
queue = { { 0x32, 0x5000, 1 }, { 0x10, 0x48A0, 1 }, { 0x32, 0x48AE, 1 } }
run()
check(row(3) == "Waiting for data..." and #queue == 0, "other S.Port messages")

print(passed .. " checks passed, " .. failed .. " failed")
if os and os.exit and failed > 0 then os.exit(1) end
return failed
