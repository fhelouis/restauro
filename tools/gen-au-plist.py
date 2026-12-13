#!/usr/bin/env python3
# Info.plist dell'Audio Unit: RESTAURO intero e un componente per ogni modulo staccato (stessi codici di plugin/au/RestauroAU.h).
# uso: tools/gen-au-plist.py   (da RESTAURO; riscrive plugin/au/Info.plist)
import re
V = re.search(r'kRestauroVersion = "([\d.]+)"', open('plugin/core/RestauroCore.h').read()).group(1)
codes = re.findall(r"'(Rs\w\w)'", open('plugin/au/RestauroAU.h').read().split('ModuleSubtype')[1])
names = re.findall(r'"FCP RESTAURO ([^"]+)"', open('plugin/vst3/RestauroVST3.cpp').read().split('kModuleClass[] = {')[1].split('};')[0])
assert len(codes) == len(names) == 14
a, b, c = map(int, V.split('.')); num = (a << 16) + (b << 8) + c
def comp(sub, name, desc):
    return f"""		<dict>
			<key>type</key><string>aufx</string>
			<key>subtype</key><string>{sub}</string>
			<key>manufacturer</key><string>Fcpl</string>
			<key>name</key><string>FCP Plugins: {name}</string>
			<key>description</key><string>{desc}</string>
			<key>version</key><integer>{num}</integer>
			<key>factoryFunction</key><string>RestauroAUFactory</string>
			<key>sandboxSafe</key><true/>
			<key>tags</key><array><string>Effects</string><string>Restoration</string><string>Stereo</string></array>
		</dict>
"""
p = 'plugin/au/Info.plist'; s = open(p).read()
i = s.index('\t<key>AudioComponents</key>')
s = re.sub(r'(<key>CFBundle(?:ShortVersionString|Version)</key><string>)[^<]+', r'\g<1>' + V, s[:i])
s += '\t<key>AudioComponents</key>\n\t<array>\n' + comp('Rstr', 'FCP RESTAURO', 'Audio restoration with AI assistant')
s += ''.join(comp(x, 'FCP RESTAURO ' + n, n + ', one module of FCP RESTAURO') for x, n in zip(codes, names)) + '\t</array>\n</dict>\n</plist>\n'
open(p, 'w').write(s)
v = 'plugin/vst3/Info.plist'; t = open(v).read()
open(v, 'w').write(re.sub(r'(<key>CFBundle(?:ShortVersionString|Version)</key><string>)[^<]+', r'\g<1>' + V, t))
