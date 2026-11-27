# Regenerates page.h from page.html. Run: python make_page_h.py   (page.h is what the ESP sketch compiles)
import pathlib
here = pathlib.Path(__file__).parent
html = (here / 'page.html').read_text(encoding='utf-8')
assert ')rawliteral' not in html
out = ('// Generated from page.html by make_page_h.py. Edit page.html, then re-run the script.\n'
       '#pragma once\n#include <pgmspace.h>\n'
       'static const char PAGE_HTML[] PROGMEM = R"rawliteral(' + html + ')rawliteral";\n')
(here / 'elevox_esp07s_hook_monitor_v0_1_2' / 'page.h').write_text(out, encoding='utf-8')
print('page.h written,', len(html), 'bytes of HTML')
