import random
from PIL import Image, ImageDraw, ImageFilter, ImageFont
exec(open('wolf2.py').read().split('def render')[0])
S=4
F='/home/user/nyxcore/fonts/'
def grad(w,h,c0,c1):
    im=Image.new('RGB',(w,h)); d=ImageDraw.Draw(im)
    for y in range(h):
        t=y/h; d.line([(0,y),(w,y)],fill=tuple(int(a+(b-a)*t) for a,b in zip(c0,c1)))
    return im

def crescent_mask(size, cx, cy, r, cut=0.62, lift=0.28):
    m=Image.new('L',size,0); d=ImageDraw.Draw(m)
    d.ellipse((cx-r,cy-r,cx+r,cy+r),fill=255)
    d.ellipse((cx-r+r*cut,cy-r-r*lift,cx+r+r*cut,cy+r-r*lift),fill=0)
    return m

def moon(im, cx, cy, r, style):
    W,H=im.size
    if style=='warm':
        col_a,col_b,glow=(255,226,160),(255,196,110),(255,210,140)
    else:
        col_a,col_b,glow=(150,120,255),(90,190,255),(140,150,255)
    g=Image.new('RGBA',im.size,(0,0,0,0)); gd=ImageDraw.Draw(g)
    gd.ellipse((cx-r*1.9,cy-r*1.9,cx+r*1.9,cy+r*1.9),fill=glow+(55,))
    g=g.filter(ImageFilter.GaussianBlur(r*0.8)); im.paste(g,(0,0),g)
    fill=Image.new('RGB',im.size)
    fd=ImageDraw.Draw(fill)
    for x in range(int(cx-r),int(cx+r)+1):
        t=(x-(cx-r))/(2*r); fd.line([(x,cy-r),(x,cy+r)],fill=tuple(int(a+(b-a)*t) for a,b in zip(col_a,col_b)))
    im.paste(fill,(0,0),crescent_mask(im.size,cx,cy,r))

def scene(w,h,style,name,title=False):
    im=grad(w,h,(10,9,30),(52,30,90))
    d=ImageDraw.Draw(im); rnd=random.Random(7)
    for _ in range(int(w*h/4000)):
        x,y=rnd.randrange(w),rnd.randrange(int(h*0.7)); b=rnd.randrange(120,255)
        d.point((x,y),fill=(b,b,min(255,b+20)))
    moon(im, int(w*0.70), int(h*0.30), int(h*0.18), style)
    # далекі гори
    big=Image.new('RGBA',(w*S,h*S),(0,0,0,0)); bd=ImageDraw.Draw(big)
    bd.polygon([(0,h*0.78*S),(w*0.15*S,h*0.66*S),(w*0.3*S,h*0.74*S),(w*0.5*S,h*0.62*S),(w*0.68*S,h*0.72*S),
                (w*0.85*S,h*0.64*S),(w*S,h*0.70*S),(w*S,h*S),(0,h*S)],fill=(36,24,66,255))
    # скеля зліва з краєм-уступом
    cliff_top=h*0.70
    rock=[(0,cliff_top+10),(w*0.08,cliff_top+2),(w*0.14,cliff_top+6),(w*0.22,cliff_top-2),(w*0.30,cliff_top+1),
          (w*0.38,cliff_top),(w*0.405,cliff_top+12),(w*0.395,cliff_top+40),(w*0.42,cliff_top+70),(w*0.40,cliff_top+120),
          (w*0.44,h),(0,h)]
    bd.polygon([(x*S,y*S) for x,y in rock],fill=(14,12,28,255))
    # вовк на краю: його земля y=434 -> cliff_top
    sc=h/800*1.25; ox=w*0.37-338*sc; oy=cliff_top-434*sc
    T=lambda x,y: ((x*sc+ox)*S,(y*sc+oy)*S)
    wolf(bd,T,(14,12,28,255),(0,0,0,0))
    big=big.resize((w,h),Image.LANCZOS); im.paste(big,(0,0),big)
    if title:
        d=ImageDraw.Draw(im)
        d.text((int(w*0.06),int(h*0.08)),'NyxOS',font=ImageFont.truetype(F+'Inter-SemiBold.otf',int(h*0.09)),fill=(235,230,255))
    im.save(name)
scene(1280,800,'warm','scene-warm.png',True)
scene(1280,800,'logo','scene-logo.png',True)
