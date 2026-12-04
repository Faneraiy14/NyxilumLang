from PIL import Image, ImageDraw, ImageFont
F='/home/user/nyxcore/fonts/'
f=lambda s,b=False: ImageFont.truetype(F+('Inter-SemiBold.otf' if b else 'Inter-Regular.otf'),s)
W,H=1100,880
im=Image.new('RGB',(W,H),(14,12,30)); d=ImageDraw.Draw(im)
BG=(28,27,48); TB=(36,34,62); TXT=(240,238,255); DIM=(160,156,200); ACC=(124,108,255); RED=(220,80,96); MOON=(255,214,140)
d.text((40,24),'Кнопки вікна — свої, без кружечків (наведення миші — праворуч у кожному рядку)',font=f(20,True),fill=TXT)
def win(y,label,desc,draw_btns):
    x0,x1=40,700
    d.rounded_rectangle((x0,y,x1,y+120),12,fill=BG,outline=(70,66,110))
    d.rounded_rectangle((x0,y,x1,y+40),12,fill=TB); d.rectangle((x0,y+20,x1,y+40),fill=TB)
    draw_btns(x0,x1,y)
    d.text((740,y+4),label,font=f(17,True),fill=MOON)
    yy=y+32
    for line in desc:
        d.text((740,yy),line,font=f(14),fill=DIM); yy+=22
def icon_min(x,y,c): d.line((x-6,y,x+6,y),fill=c,width=2)
def icon_max(x,y,c): d.rounded_rectangle((x-6,y-6,x+6,y+6),2,outline=c,width=2)
def icon_x(x,y,c): d.line((x-6,y-6,x+6,y+6),fill=c,width=2); d.line((x-6,y+6,x+6,y-6),fill=c,width=2)
# 1 лінійні іконки
def b1(x0,x1,y):
    d.text((x0+16,y+11),'Файли',font=f(15,True),fill=TXT)
    cy=y+20
    for i,(fn,hover) in enumerate([(icon_x,False),(icon_max,False),(icon_min,True)]):
        cx=x1-24-i*40
        if hover: d.rounded_rectangle((cx-15,cy-13,cx+15,cy+13),7,fill=(60,56,100))
        fn(cx,cy,TXT)
    # окремий приклад наведення на закрити
    cx=x1-24-3*40-60
win(80,'1. Лінійні значки',['«згорнути», «на весь екран», «закрити» тонкими лініями;',
    'наведення - м\'який заокруглений квадрат,','«закрити» при наведенні - червоний.','Чисто й звично (близько до Windows/GNOME).'],b1)
# варіант 1 з наведенням на закрити
def b1b(x0,x1,y):
    d.text((x0+16,y+11),'Термінал',font=f(15,True),fill=TXT); cy=y+20
    cx=x1-24; d.rounded_rectangle((cx-15,cy-13,cx+15,cy+13),7,fill=RED); icon_x(cx,cy,(255,255,255))
    icon_max(x1-64,cy,TXT); icon_min(x1-104,cy,TXT)
win(220,'   …і наведення на «закрити»',[''],b1b)
# 2 лише закрити + меню вікна
def b2(x0,x1,y):
    d.text((x0+16,y+11),'Файли',font=f(15,True),fill=TXT); cy=y+20
    icon_x(x1-24,cy,TXT)
    for k in range(3): d.ellipse((x1-66+k*7-2,cy-2,x1-66+k*7+2,cy+2),fill=DIM)
win(360,'2. Мінімум: «закрити» і меню «...»',['лише «закрити»; згорнути/на весь екран -','у меню «...» і подвійним кліком по заголовку.','Найспокійніше, мало деталей.'],b2)
# 3 значок програми зліва + назва, кнопки групою-пігулкою
def b3(x0,x1,y):
    d.rounded_rectangle((x0+12,y+10,x0+32,y+30),5,fill=ACC)
    d.text((x0+42,y+11),'Файли',font=f(15,True),fill=TXT); cy=y+20
    d.rounded_rectangle((x1-130,y+7,x1-10,y+33),13,fill=(48,45,82))
    icon_min(x1-108,cy,TXT); icon_max(x1-70,cy,TXT); icon_x(x1-32,cy,TXT)
win(500,'3. Значок програми + кнопки «пігулкою»',['ліворуч значок і назва; праворуч три значки','в одній заокругленій плашці.','Своє й упізнаване, пасує до панелі-пігулки.'],b3)
# 4 місячний: закрити - серп, що «заходить»
def b4(x0,x1,y):
    d.text((x0+16,y+11),'Файли',font=f(15,True),fill=TXT); cy=y+20
    icon_min(x1-104,cy,DIM); icon_max(x1-64,cy,DIM)
    cx=x1-24; d.ellipse((cx-8,cy-8,cx+8,cy+8),fill=MOON); d.ellipse((cx-4,cy-11,cx+12,cy+5),fill=TB)
win(640,'4. Місячний акцент',['як 1, але активне вікно має маленький серп','біля назви або серп замість «закрити».','Фірмово, але «закрити»-серп менш очевидний.'],b4)
d.text((40,800),'Можна змішати: напр. 3 (значок + пігулка) з кольорами C і панеллю з A.',font=f(15),fill=DIM)
im.save('titlebars.png')
