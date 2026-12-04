exec(open('scene.py').read().split("scene(1280,800")[0])
from PIL import ImageFont
def emblem(D, style):
    big=Image.new('RGBA',(D*S,D*S),(0,0,0,0)); bd=ImageDraw.Draw(big)
    bd.ellipse((0,0,D*S-1,D*S-1),fill=(255,255,255,255))
    mask=big.split()[3].resize((D,D),Image.LANCZOS)
    im=grad(D,D,(12,10,34),(60,34,100))
    moon(im,int(D*0.62),int(D*0.36),int(D*0.22),style)
    lay=Image.new('RGBA',(D*S,D*S),(0,0,0,0)); ld=ImageDraw.Draw(lay)
    ct=D*0.76
    ld.polygon([(x*S,y*S) for x,y in [(0,ct+4),(D*0.30,ct-2),(D*0.58,ct),(D*0.62,ct+10),(D*0.60,ct+30),(D*0.66,D),(0,D)]],fill=(14,12,28,255))
    sc=D/800*1.5; ox=D*0.56-338*sc; oy=ct-434*sc
    T=lambda x,y: ((x*sc+ox)*S,(y*sc+oy)*S)
    wolf(ld,T,(14,12,28,255),(0,0,0,0))
    lay=lay.resize((D,D),Image.LANCZOS); im.paste(lay,(0,0),lay)
    out=Image.new('RGBA',(D,D),(0,0,0,0)); out.paste(im,(0,0),mask); return out
def logo(D, style, bg):
    im=Image.new('RGB',(D*4,D*4),bg)
    moon_flat(im, D*2, D*2, int(D*1.7), style)
    return im.resize((D,D),Image.LANCZOS)
def moon_flat(im,cx,cy,r,style):
    col_a,col_b=((255,226,160),(255,196,110)) if style=='warm' else ((150,120,255),(90,190,255))
    fill=Image.new('RGB',im.size); fd=ImageDraw.Draw(fill)
    for x in range(cx-r,cx+r+1):
        t=(x-(cx-r))/(2*r); fd.line([(x,cy-r),(x,cy+r)],fill=tuple(int(a+(b-a)*t) for a,b in zip(col_a,col_b)))
    im.paste(fill,(0,0),crescent_mask(im.size,cx,cy,r))
scene(1280,800,'warm','scene-warm.png',True)
scene(1280,800,'logo','scene-logo.png',True)
B=Image.new('RGB',(1600,1180),(12,11,26)); d=ImageDraw.Draw(B)
fT=ImageFont.truetype(F+'Inter-SemiBold.otf',30); f=ImageFont.truetype(F+'Inter-Regular.otf',17); fS=ImageFont.truetype(F+'Inter-SemiBold.otf',18)
d.text((40,28),'NyxOS — талісман і логотип (ескіз 2, 20.11.2026)',font=fT,fill=(240,236,255))
d.text((40,70),'Вовк Clan виє на краю скелі; місяць — логотип. Ліворуч — тепла луна, праворуч — луна в кольорах логотипа.',font=f,fill=(160,156,200))
for i,n in enumerate(['scene-warm.png','scene-logo.png']):
    im=Image.open(n).resize((740,462),Image.LANCZOS); B.paste(im,(40+i*780,110))
d.text((40,600),'ЕМБЛЕМА (екран старту, «Про систему», сайт)',font=fS,fill=(255,210,130))
for i,st in enumerate(['warm','logo']):
    e=emblem(300,st); B.paste(e,(40+i*330,640),e)
d.text((740,600),'ЛОГОТИП — МІСЯЦЬ (160 / 64 / 32 / 16 px, темне й світле тло)',font=fS,fill=(255,210,130))
x=740
for st in ['warm','logo']:
    for j,bg in enumerate([(12,11,26),(245,242,250)]):
        y=640+j*200 if st=='warm' else 640+j*200
        xx=x
        for D in [160,64,32,16]:
            B.paste(logo(D,st,bg),(xx,y+ (160-D)//2)); xx+=D+18
    x+=420
d.text((40,1100),'Силует намальовано кодом (полігони) — це ескіз: пропорції й поза. Остаточний — векторний (SVG) після твого вибору.',font=f,fill=(160,156,200))
B.save('brand-board.png'); print(B.size)
