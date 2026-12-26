"""make_tokens.py: tokens.json and tokens.css from the two sources: shared_ui/C4dUi.cpp (apps) and web/site.css (website)."""
import json, os, re
H = os.path.dirname(os.path.abspath(__file__)); D = os.path.dirname(H); rd = lambda *p: open(os.path.join(D, *p), encoding='utf-8').read()
src = rd('shared_ui', 'C4dUi.cpp')
def pal(name):
    body = src[src.index('Palette Palette::' + name):]; body = body[:body.index('return p;')]
    return {k: '#' + v.upper() + (f' / {float(a.rstrip("f")):.0%}' if a else '') for k, v, a in re.findall(r'c\["(\w+)"\]\s*=\s*hex\(0x([0-9A-Fa-f]{6})(?:,\s*([\d.]+f?))?\)', body)}
dark = pal('darkDefault'); light = {**dark, **pal('lightDefault')}
root = re.search(r':root \{(.*?)\n\}', rd('web', 'site.css'), re.S)[1]
web = dict((k, v.strip()) for k, v in re.findall(r'--([\w-]+):\s*([^;]+);', root))
json.dump({'version': rd('VERSION').strip(), 'app': {'dark': dark, 'light': light, 'font': 'Roboto', 'mono': 'Inconsolata', 'fontSize': 15, 'iconSize': 26, 'radius': 0}, 'web': web}, open(os.path.join(H, 'tokens.json'), 'w', encoding='utf-8'), indent=1)
open(os.path.join(H, 'tokens.css'), 'w', encoding='utf-8', newline='\n').write('/* made by make_tokens.py */\n:root {\n' + ''.join(f'  --{k}: {v};\n' for k, v in web.items()) + ''.join(f'  --app-{k}: {v};\n' for k, v in dark.items() if '/' not in v) + '}\n')
print(len(dark), 'app colours,', len(web), 'web tokens')
