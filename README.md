# fabart

An e-paper departure board for the Seeed TRMNL 7.5″ OG DIY Kit. It shows up to
four stops, with a walking time for each and a marker when a departure is too
close to catch. The ESP32 fetches departures directly from Transitous over
Wi-Fi. Power it over USB-C.

## Configure and flash

1. Install Arduino CLI, the Espressif ESP32 core, and ArduinoJson. The build was
   checked with ESP32 core 3.3.12 and ArduinoJson 7.4.3. From the repo root,
   fetch the pinned Seeed_GFX2 library with `git submodule update --init`.

2. Copy [settings.example.h](firmware/settings.example.h) to
   `firmware/settings.h`. Set your Wi-Fi credentials and each stop's ID, label,
   and walking time. Set `SHOW_COUNTDOWNS` to `false` for scheduled or estimated
   departure times on the clock. For example, look up Doberaner Platz with:

   ```sh
   curl -fsSG https://api.transitous.org/api/v1/geocode \
     -A 'fabart/0.1 (+https://github.com/pixeleng/fabart)' \
     --data-urlencode 'text=Rostock Doberaner Platz' | jq -r '.[] | select(.type == "STOP") | [.id, .name] | @tsv'
   ```

3. Connect the kit with a USB data cable. Run `arduino-cli board list` and
   substitute its port in this command. For the screen connector and jumper, see
   the [Seeed EE04 guide](https://wiki.seeedstudio.com/epaper_ee04/).

   ```sh
   arduino-cli compile --upload --port /dev/ttyACM0 \
     --fqbn esp32:esp32:XIAO_ESP32S3_Plus:PSRAM=opi \
     --library lib/Seeed_GFX2 \
     firmware
   ```

The Wi-Fi icon shows connection status. The screen marks live estimates as
`Live` and timetable departures as `Plan`, once per stop when all shown rows
share a source.

Departure data from [Transitous](https://transitous.org/sources/).

## Offline timetable

While online, the board downloads scheduled departures once an hour and saves
them to flash. With a valid clock it can show saved departures as `Plan` even
after a restart. With a saved timetable, if the clock needs setting, the editor
opens at startup and closes when Wi-Fi sets the time, unless you have pending
edits. Press KEY3 to open it again. KEY1 decreases the selected value and KEY2
increases it. Tap KEY3 to cycle through the fields from left to right, or hold
it to save. The editor starts from the last saved timetable's download time when
available. The displayed time updates every minute until you edit it.

Use the same menu to set the Wi-Fi country and time zone. These settings survive
a restart. For channels 12 and 13, select the country where the board is used.
The time zones are sorted by standard UTC offset. When two offsets appear, the
second is for daylight saving time.

The clock can drift during extended offline use. Reconnect for time sync or set
the clock again with KEY3 to keep countdowns accurate.

When offline, the board checks for the configured network once a minute. It
turns the radio off and enters light sleep between scans and display updates.

## Print and assemble

1. Print the [bezel](case/wall-bezel.stl) and [back tray](case/wall-back.stl)
   flat as supplied. Fill the engraved credits on the lower bezel with a
   contrasting paint so the text is legible. Edit
   [wall-case.scad](case/wall-case.scad) to change the fit.
2. Fit four short M3 heat-set inserts, 4 mm long, into the empty bezel. Dry-fit
   the screen with the ribbon at the bottom and secure its inactive side borders
   with thin removable tape.
3. Fit four M2 heat-set inserts, 4 mm long, into the tray. Mount the EE04 with
   four M2 × 5 mm screws with heads up to 4 mm wide, facing USB-C toward the
   opening. Connect the screen with the kit's ribbon extension and leave room
   for it to curve. If you use the supplied battery, check its fit before
   closing the case. Secure it to the tray clear of screws and the ribbon,
   connect it to the EE04 JST socket, and leave the battery switch on.
4. Close the case with four M3 × 20 mm pan-head screws. Hang it on two level
   screws spaced 114 mm apart, with about 4 mm of space behind the heads.

The tray uses the
[EE04 v1.2 mounting pattern](https://wiki.seeedstudio.com/epaper_ee04/#resources).
Check the board, panel, and USB plug fit before assembly.
