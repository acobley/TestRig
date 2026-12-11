# TestRig's app icon: a flask, one wave in, rainbow waves out.
# python3 tools/make-icon.py Resources/TestRigIcon.svg
# The transparent 1024x1024 rect keeps the margin: juceaide sizes an SVG
# icon by its drawn content, and would otherwise crop to the rounded square.
import math
W=1024
def wave(x0,y0,x1,y1,amp,cycles,n=120,taper=True):
    pts=[]
    for i in range(n+1):
        t=i/n
        x=x0+(x1-x0)*t; yb=y0+(y1-y0)*t
        a=amp*(math.sin(math.pi*t) if taper else 1)
        a = amp*min(1,t*2.5) if taper else amp
        y=yb+a*math.sin(2*math.pi*cycles*t)
        pts.append(f"{x:.1f},{y:.1f}")
    return "M"+" L".join(pts)
# flask geometry
L=lambda y: 452-(y-440)*167/290
R=lambda y: 572+(y-440)*167/290
yin=660
inwave=wave(132,yin,L(yin)+4,yin,22,2.0,taper=False)
cols=["#c8786e","#c99a5c","#9fb36f","#6fa3a0","#7b93c8","#9a84c0"]
outs=[]
starts=[612,636,660,684,708,732]
ends=[560,602,644,686,728,770]
freqs=[1.6,2.1,2.7,3.3,4.0,4.8]
for c,ys,ye,f in zip(cols,starts,ends,freqs):
    outs.append(f'<path d="{wave(R(ys)-4,ys,900,ye,12,f)}" stroke="{c}" stroke-width="9" fill="none" stroke-linecap="round" stroke-linejoin="round" opacity="0.92"/>')
ly=598
liquid=f"M{L(ly):.1f},{ly} C{L(ly)+80:.1f},{ly-14} {R(ly)-80:.1f},{ly+14} {R(ly):.1f},{ly} L739,730 Q759,782 704,790 L320,790 Q265,782 285,730 Z"
flask="M452,250 L452,440 L285,730 Q265,782 320,790 L704,790 Q759,782 739,730 L572,440 L572,250"
svg=f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{W}" viewBox="0 0 1024 1024">
<defs>
<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2b2d31"/><stop offset="1" stop-color="#151617"/></linearGradient>
<linearGradient id="liq" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3f6f9e" stop-opacity="0.55"/><stop offset="1" stop-color="#22405e" stop-opacity="0.75"/></linearGradient>
<linearGradient id="glass" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#ffffff" stop-opacity="0.10"/><stop offset="0.5" stop-color="#ffffff" stop-opacity="0.03"/><stop offset="1" stop-color="#ffffff" stop-opacity="0.08"/></linearGradient>
</defs>
<rect x="0" y="0" width="1024" height="1024" fill="#000000" fill-opacity="0"/>
<rect x="100" y="100" width="824" height="824" rx="185" ry="185" fill="url(#bg)"/>
<rect x="101.5" y="101.5" width="821" height="821" rx="184" ry="184" fill="none" stroke="#ffffff" stroke-opacity="0.08" stroke-width="3"/>
<path d="{flask} Z" fill="url(#glass)"/>
<path d="{liquid}" fill="url(#liq)"/>
<path d="{inwave}" stroke="#e6e6e6" stroke-width="12" fill="none" stroke-linecap="round" stroke-linejoin="round" opacity="0.9"/>
{''.join(outs)}
<path d="{flask}" fill="none" stroke="#d9dde2" stroke-width="16" stroke-linejoin="round" stroke-linecap="round"/>
<rect x="426" y="232" width="172" height="30" rx="15" ry="15" fill="#d9dde2"/>
<path d="M478,300 L478,452 L330,708" fill="none" stroke="#ffffff" stroke-opacity="0.22" stroke-width="8" stroke-linecap="round"/>
</svg>'''
import sys; open(sys.argv[1] if len(sys.argv)>1 else 'TestRigIcon.svg','w').write(svg)
