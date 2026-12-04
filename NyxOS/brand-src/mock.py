from PIL import Image, ImageDraw, ImageFont, ImageFilter
F='/home/user/nyxcore/fonts/'
def f(sz, bold=False): return ImageFont.truetype(F+('Inter-SemiBold.otf' if bold else 'Inter-Regular.otf'), sz)
W,H=1280,800

def grad(c0,c1,w=W,h=H):
    im=Image.new('RGB',(w,h)); d=ImageDraw.Draw(im)
    for y in range(h):
        t=y/h; d.line([(0,y),(w,y)],fill=tuple(int(a+(b-a)*t) for a,b in zip(c0,c1)))
    return im

def moon(im, cx, cy, r, col=(255,214,140), glow=True):
    if glow:
        g=Image.new('RGBA',im.size,(0,0,0,0)); gd=ImageDraw.Draw(g)
        gd.ellipse((cx-r*2,cy-r*2,cx+r*2,cy+r*2),fill=col+(45,))
        g=g.filter(ImageFilter.GaussianBlur(r)); im.paste(g,(0,0),g)
    m=Image.new('L',im.size,0); md=ImageDraw.Draw(m)
    md.ellipse((cx-r,cy-r,cx+r,cy+r),fill=255)
    md.ellipse((cx-r+int(r*0.6),cy-r-int(r*0.3),cx+r+int(r*0.6),cy+r-int(r*0.3)),fill=0)
    im.paste(Image.new('RGB',im.size,col),(0,0),m)

def shadow(im, box, rad, off=10, blur=18, alpha=140):
    s=Image.new('RGBA',im.size,(0,0,0,0)); sd=ImageDraw.Draw(s)
    x0,y0,x1,y1=box; sd.rounded_rectangle((x0,y0+off,x1,y1+off),rad,fill=(0,0,0,alpha))
    s=s.filter(ImageFilter.GaussianBlur(blur)); im.paste(s,(0,0),s)

def window(im, box, title, theme, body):
    x0,y0,x1,y1=box; rad=theme['rad']
    shadow(im, box, rad)
    d=ImageDraw.Draw(im)
    d.rounded_rectangle(box,rad,fill=theme['win'],outline=theme['winline'])
    d.rounded_rectangle((x0,y0,x1,y0+40),rad,fill=theme['title'])
    d.rectangle((x0,y0+rad,x1,y0+40),fill=theme['title'])
    d.text((x0+18,y0+11),title,font=f(15,True),fill=theme['titletext'])
    for i,c in enumerate(theme['btns']):
        cx=x1-22-i*26; d.ellipse((cx-7,y0+13,cx+7,y0+27),fill=c)
    body(d, x0, y0+40, x1, y1, theme)

def files_body(d,x0,y0,x1,y1,t):
    d.rectangle((x0+1,y0,x0+170,y1-1),fill=t['side'])
    for i,s in enumerate(['Домівка','Документи','Зображення','Ігри','/system']):
        y=y0+18+i*34
        if i==0: d.rounded_rectangle((x0+10,y-6,x0+160,y+22),8,fill=t['accent'])
        d.text((x0+24,y),s,font=f(14),fill=t['sel_text'] if i==0 else t['text'])
    items=[('Pictures','тека'),('.games','тека'),('нотатки.txt','2 КБ'),('план.txt','5 КБ'),('скріншот.bmp','1.4 МБ')]
    d.text((x0+190,y0+14),'/home/tester',font=f(13),fill=t['dim'])
    for i,(n,s) in enumerate(items):
        y=y0+46+i*36
        if i==2: d.rounded_rectangle((x0+182,y-6,x1-12,y+26),8,fill=t['hover'])
        ic=t['accent'] if s=='тека' else t['dim']
        d.rounded_rectangle((x0+194,y,x0+212,y+18),4,fill=ic)
        d.text((x0+224,y),n,font=f(14),fill=t['text'])
        d.text((x1-90,y),s,font=f(13),fill=t['dim'])

def menu(im, box, t):
    x0,y0,x1,y1=box; shadow(im,box,t['rad'])
    d=ImageDraw.Draw(im)
    d.rounded_rectangle(box,t['rad'],fill=t['menu'],outline=t['winline'])
    d.rounded_rectangle((x0+16,y0+16,x1-16,y0+50),12,fill=t['search'])
    d.text((x0+32,y0+24),'Пошук програм і файлів',font=f(14),fill=t['dim'])
    secs=[('Робота',['Термінал','Файли','Браузер']),('Ігри',['Ігровий центр']),('Система',['Налаштування','Диспетчер задач','Мережа і пристрої','Встановити NyxOS'])]
    y=y0+70
    for s,items in secs:
        d.text((x0+24,y),s.upper(),font=f(11,True),fill=t['dim']); y+=22
        for j,it in enumerate(items):
            if it=='Файли': d.rounded_rectangle((x0+12,y-5,x1-12,y+25),8,fill=t['accent'])
            d.rounded_rectangle((x0+24,y,x0+42,y+18),5,fill=t['icon'])
            d.text((x0+54,y),it,font=f(14),fill=t['sel_text'] if it=='Файли' else t['text']); y+=32
        y+=8
    d.line((x0+16,y1-56,x1-16,y1-56),fill=t['winline'])
    d.ellipse((x0+22,y1-44,x0+54,y1-12),fill=t['accent'])
    d.text((x0+31,y1-38),'T',font=f(15,True),fill=(255,255,255))
    d.text((x0+66,y1-36),'tester',font=f(14,True),fill=t['text'])
    px,py=x1-40,y1-28
    d.arc((px-9,py-9,px+9,py+9),300,240,fill=t['dim'],width=2); d.line((px,py-12,px,py-1),fill=t['dim'],width=2)

def variant(name, t, panel):
    im=grad(t['bg0'],t['bg1']); moon(im, t['moon'][0], t['moon'][1], t['moon'][2], glow=t.get('glow',True))
    d=ImageDraw.Draw(im)
    if t.get('logo'):
        d.text((W-330,H-230),'NyxOS',font=f(64,True),fill=t['logo'])
    window(im,(420,90,1080,450),'Файли',t,files_body)
    panel(im,t)
    im.save(name+'.png')

def dock(im,t):
    box=(W//2-300,H-74,W//2+300,H-18); shadow(im,box,20,6,14,120)
    d=ImageDraw.Draw(im); d.rounded_rectangle(box,20,fill=t['panel'],outline=t['winline'])
    d.rounded_rectangle((box[0]+12,box[1]+10,box[0]+48,box[3]-10),10,fill=t['accent'])
    moon_small(d,box[0]+30,box[1]+28,t)
    for i,c in enumerate([t['icon']]*5):
        x=box[0]+76+i*52; d.rounded_rectangle((x,box[1]+10,x+36,box[3]-10),10,fill=c)
    d.ellipse((box[0]+76+52+14,box[3]-7,box[0]+76+52+22,box[3]-3),fill=t['accent'])
    d.text((box[2]-110,box[1]+11),'00:28',font=f(15,True),fill=t['text'])
    d.text((box[2]-110,box[1]+31),'21 листопада',font=f(11),fill=t['dim'])
    menu(im,(W//2-300,H-74-500,W//2+60,H-90),t)

def moon_small(d,cx,cy,t):
    d.ellipse((cx-9,cy-9,cx+9,cy+9),fill=(255,214,140)); d.ellipse((cx-4,cy-12,cx+13,cy+5),fill=t['accent'])

def bar(im,t):
    d=ImageDraw.Draw(im); d.rectangle((0,H-48,W,H),fill=t['panel']); d.line((0,H-48,W,H-48),fill=t['winline'])
    d.rounded_rectangle((8,H-42,52,H-6),10,fill=t['accent']); moon_small(d,30,H-24,t)
    for i,n in enumerate(['Файли','Термінал']):
        x=66+i*150; d.rounded_rectangle((x,H-42,x+140,H-6),10,fill=t['hover'] if i==0 else t['panel'])
        d.rounded_rectangle((x+10,H-33,x+28,H-15),5,fill=t['icon']); d.text((x+36,H-34),n,font=f(14),fill=t['text'])
        if i==0: d.rectangle((x+50,H-8,x+90,H-6),fill=t['accent'])
    d.text((W-130,H-40),'00:28',font=f(15,True),fill=t['text']); d.text((W-130,H-21),'21 листопада',font=f(11),fill=t['dim'])
    menu(im,(8,H-56-490,368,H-56),t)

A=dict(bg0=(14,12,34),bg1=(58,32,92),moon=(1170,90,40),rad=14,win=(28,27,48),winline=(70,66,110),title=(36,34,62),titletext=(240,238,255),
       btns=[(232,96,110),(255,200,110),(120,200,140)],side=(32,30,55),accent=(124,108,255),sel_text=(255,255,255),text=(225,222,245),dim=(150,146,190),
       hover=(48,45,82),menu=(28,27,48),search=(40,38,68),icon=(90,84,150),panel=(30,28,52),logo=(80,70,140))
B=dict(bg0=(246,240,230),bg1=(226,214,240),moon=(1170,90,40),glow=False,rad=14,win=(255,253,250),winline=(222,214,232),title=(248,244,252),titletext=(40,30,70),
       btns=[(232,96,110),(240,180,80),(110,190,130)],side=(244,240,250),accent=(110,86,220),sel_text=(255,255,255),text=(40,36,60),dim=(130,124,150),
       hover=(236,230,250),menu=(255,253,250),search=(240,236,248),icon=(180,168,230),panel=(255,253,250),logo=(200,190,230))
C=dict(bg0=(8,10,24),bg1=(20,26,58),moon=(1170,90,40),rad=6,win=(22,24,38),winline=(48,52,80),title=(22,24,38),titletext=(230,232,250),
       btns=[(200,80,90),(90,96,130),(90,96,130)],side=(18,20,32),accent=(255,186,90),sel_text=(30,20,10),text=(220,224,240),dim=(130,136,170),
       hover=(36,40,62),menu=(22,24,38),search=(32,36,56),icon=(70,78,120),panel=(16,18,30),logo=(60,64,110))
variant('A-nichne-sklo',A,dock)
variant('B-svitlyi-misiats',B,bar)
variant('C-temnyi-strogyi',C,bar)
