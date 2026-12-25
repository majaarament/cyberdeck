# Pocket pal for the CrowPanel 2.1" knob (DHE03921D)
Build: `docker run --rm -v $PWD:/p -w /p espressif/idf:v5.4.2 idf.py build` (ESP-IDF 5.4.2). Pictures: `characters/*.svg`, then `tools/make_assets.sh` (Node with playwright-core, Python with Pillow and fonttools).
- New animal: copy a file in `characters/`, keep the ids, rebuild the pictures. It shows up on the phone page by itself.
- Music: everything Spotify is in `main/net.c` (`do_spotify`, `do_cover`) and `track_parse` in `main/logic.c`.
- Screens: `main/ui.c`. Colors are in the `PAGE` table at the top.
- Tests: `test/run.sh` draws every screen, `test/ics_check.py` compares the calendar reader with recurring-ical-events, `test/e2e.py` and `test/e2e2.py` use the program on a simulated chip (build with `test/sdkconfig.sim`) with `test/mock.py`.
- Font: Fredoka, SIL Open Font License (`fonts/OFL.txt`). `test/json` is cJSON (MIT).
