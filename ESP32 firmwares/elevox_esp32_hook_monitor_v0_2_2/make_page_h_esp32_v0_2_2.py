# Regenerates page_esp32_v0_2_2.h from page_esp32_v0_2_2.html. Run: python make_page_h_esp32_v0_2_2.py
# (the .h file is what the ESP32 sketch compiles)
import pathlib
here = pathlib.Path(__file__).parent
html = (here / 'page_esp32_v0_2_2.html').read_text(encoding='utf-8')
assert ')rawliteral' not in html
out = ('// Generated from page_esp32_v0_2_2.html by make_page_h_esp32_v0_2_2.py. Edit the .html, then re-run the script.\n'
       '#pragma once\n#include <pgmspace.h>\n'
       'static const char PAGE_HTML[] PROGMEM = R"rawliteral(' + html + ')rawliteral";\n')
(here / 'elevox_esp32_hook_monitor_v0_2_2' / 'page_esp32_v0_2_2.h').write_text(out, encoding='utf-8')
print('page_esp32_v0_2_2.h written,', len(html), 'bytes of HTML')
