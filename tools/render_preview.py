"""Reconstruct the native editor for review when JUCE/macOS is unavailable.
Input JSON is emitted by PreviewData.cpp using the actual DSP. This is a
design preview, not a window capture; geometry/colors follow Plugin.cpp.
"""
from PIL import Image, ImageDraw, ImageFont
import json, math, sys
from pathlib import Path
from functools import lru_cache

data=json.load(open(sys.argv[1]))
scale=2
W,H=980,590
im=Image.new("RGB",(W*scale,H*scale),"#171b1b")
d=ImageDraw.Draw(im)
bg="#171b1b";panel="#222a29";dark="#121917";pale="#eee5cf";accent="#dba968";muted="#a4ada5";teal="#79bfb0"
PX,PY,PW,PH=65,175,883,334
@lru_cache(None)
def font(size,bold=False):
    return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans"+("-Bold" if bold else "")+".ttf",round(size*scale))
def coords(x):return tuple(round(a*scale) for a in x)
def rect(x,y,w,h,fill,outline=None,r=0):
    if r:d.rounded_rectangle(coords((x,y,x+w,y+h)),radius=round(r*scale),fill=fill,outline=outline,width=scale)
    else:d.rectangle(coords((x,y,x+w,y+h)),fill=fill,outline=outline,width=scale)
def line(a,b,fill,width=1):d.line([coords(a),coords(b)],fill=fill,width=max(1,round(width*scale)))
def text(s,x,y,w,h,size,color=pale,bold=False,align="left"):
    f=font(size,bold);bx=d.textbbox((0,0),s,font=f)
    tw=bx[2]-bx[0];th=bx[3]-bx[1]
    xx=x*scale if align=="left" else (x+w)*scale-tw if align=="right" else (x+w/2)*scale-tw/2
    yy=(y+h/2)*scale-th/2-bx[1]
    d.text((round(xx),round(yy)),s,font=f,fill=color)
def yfor(v):return PY+PH*(0-max(-70,min(0,v)))/70
def xfor(f):return PX+PW*math.log(f/20)/math.log(1000)
def note(m):return ["C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"][m%12]+str(m//12-1)
def hz(m):return 440*2**((m-69)/12)
def freq(f):return f"{f/1000:.1f}k" if 1000<=f<10000 else f"{f/1000:.0f}k" if f>=10000 else f"{f:.1f}" if f<100 else f"{f:.0f}"
rect(14,14,W-28,H-28,"#303b35",r=12)
rect(16,16,W-32,H-32,panel,r=11)
rect(31,28,4,43,teal,r=2)
text("Yodo PinkMeter",46,24,370,39,30,pale,True)
text("PINK-COMPENSATED SPECTRUM",48,64,400,17,12,muted,True)
for x,name,v in [(568,"INTEGRATED",data["integrated"]),(758,"MOMENTARY",data["momentary"])]:
    rect(x,27,190,54,dark,r=7)
    text(name,x+10,31,168,16,11,muted,True)
    text(f"{v:.1f}",x+10,47,105,30,25,pale,True)
    text("LUFS",x+112,48,65,28,12,muted,False,"right")
line((31,91),(949,91),"#405048")
text("KEY",35,108,44,30,12,muted,True)
rect(86,108,112,30,bg,"#69766c",4)
text("E",97,108,65,30,14,pale)
d.polygon([coords((179,120)),coords((189,120)),coords((184,126))],fill=accent)
rect(224,108,154,30,teal,r=5);text("AUTO MATCH",224,108,154,30,12,bg,True,"center")
rect(389,108,96,30,"#31403a",r=5);text("RESET LUFS",389,108,96,30,11.5,pale,True,"center")
text("PINK REFERENCE • AUTO",510,101,438,18,11,muted,True,"right")
ref=data["reference"]
text(f"{ref:.1f} dB/oct",510,119,438,27,22,accent,True,"right")
rect(31,155,918,382,dark,r=8)

key=4;active=52;hovered=76
start=12+key+12*math.floor(math.log2(20/hz(12+key)))
m=start;i=0
while hz(m)<20000:
    lo,hi=max(20,hz(m)),min(20000,hz(m+12));a,b=xfor(lo),xfor(hi)
    rect(a,PY,b-a,PH,"#1a2321" if i%2 else "#15201d")
    if m==active:
        # Composite the same selected-band tint used by the native editor.
        ov=Image.new("RGBA",im.size,(0,0,0,0));ImageDraw.Draw(ov).rectangle(coords((a,PY,b,PY+PH)),fill=(219,169,104,43));im=Image.alpha_composite(im.convert("RGBA"),ov).convert("RGB");d=ImageDraw.Draw(im)
    elif m==hovered:
        ov=Image.new("RGBA",im.size,(0,0,0,0));ImageDraw.Draw(ov).rectangle(coords((a,PY,b,PY+PH)),fill=(121,191,176,19));im=Image.alpha_composite(im.convert("RGBA"),ov).convert("RGB");d=ImageDraw.Draw(im)
    if i:line((a,PY),(a,PY+PH),"#46574e")
    if b-a>35:text(note(m)+"–"+note(m+12),a+1,156,b-a-2,18,11,accent if m==active else muted,True,"center")
    if i and a>PX+54 and a<PX+PW-54:text(freq(lo),a-28,510,56,22,10.5,muted,False,"center")
    i+=1;m+=12
for v in range(0,-71,-10):
    y=yfor(v);line((PX,y),(PX+PW,y),"#34433d")
    text(str(v),32,y-9,29,18,10.5,muted,False,"right")
points=[(PX+PW*i/(len(data["spectrum"])-1),yfor(v)) for i,v in enumerate(data["spectrum"])]
mask=Image.new("L",im.size);md=ImageDraw.Draw(mask)
md.polygon([coords(p) for p in points+[(PX+PW,PY+PH),(PX,PY+PH)]],fill=255)
gradient=Image.new("RGBA",im.size,(0,0,0,0));gd=ImageDraw.Draw(gradient)
for y in range(PY*scale,(PY+PH)*scale+1):
    alpha=int(58-(y-PY*scale)/(PH*scale)*52)
    gd.line((PX*scale,y,(PX+PW)*scale,y),fill=(121,191,176,alpha))
from PIL import ImageChops
gradient.putalpha(ImageChops.multiply(gradient.getchannel("A"),mask))
im=Image.alpha_composite(im.convert("RGBA"),gradient).convert("RGB");d=ImageDraw.Draw(im)
d.line([coords(p) for p in points],fill=teal,width=4,joint="curve")
y=yfor(ref);line((PX,y),(PX+PW,y),accent)
d.ellipse(coords((PX+PW-11,y-4,PX+PW-3,y+4)),fill=accent)
rect(PX+8,y-21,116,18,dark,r=4)
text(f"PINK  {ref:.1f}",PX+10,y-21,112,18,11,accent,True)
rect(PX,PY,PW,PH,None,"#52635a")
text("20 Hz",PX,510,50,22,10.5,muted)
text("20 kHz",PX+PW-63,510,63,22,10.5,muted,False,"right")
line((31,540),(949,540),"#405048")
def headphones(m,latched):
    a=xfor(max(20,hz(m)));b=xfor(min(20000,hz(m+12)))
    cx=max(PX+15,min(PX+PW-15,(a+b)*.5));cy=PY+21
    rect(cx-13,cy-13,26,26,accent if latched else dark,accent if latched else teal,6)
    col=dark if latched else teal
    # Native drawing is a cubic arch with two rounded earcups.
    pts=[(cx-7,cy+3),(cx-7,cy-1)]
    for i in range(1,33):
        t=i/32;u=1-t
        pts.append((u**3*(cx-7)+3*u*u*t*(cx-7)+3*u*t*t*(cx+7)+t**3*(cx+7),
            u**3*(cy-1)+3*u*u*t*(cy-9.5)+3*u*t*t*(cy-9.5)+t**3*(cy-1)))
    pts.append((cx+7,cy+3))
    d.line([coords(q) for q in pts],fill=col,width=round(1.7*scale),joint="curve")
    rect(cx-8.5,cy,4.5,8,col,r=1.8);rect(cx+4,cy,4.5,8,col,r=1.8)
headphones(active,True)
headphones(hovered,False)
text(f"SOLO  {note(active)}–{note(active+12)}",35,548,410,27,14,accent,True)
text("Click headphones again to clear  •  Click another to switch",425,548,522,27,12,muted,False,"right")
im.save(sys.argv[2])
