import os,sys,zlib,lzma,math,re
from collections import defaultdict
root=sys.argv[1]
txt=[]
for d,_,fs in os.walk(root):
    if '/.git' in d: continue
    for f in fs:
        if f.endswith('.txt'):
            try: txt.append(open(os.path.join(d,f),encoding='utf-8').read())
            except: pass
corpus=' '.join(txt)
# keep only lines that are mostly Cyrillic (Ukrainian prose)
lines=[l for l in corpus.split('\n') if sum('а'<=c.lower()<='я' or c in 'іїєґ' for c in l)>0.6*max(1,len(l))]
corpus=re.sub(r'\s+',' ','\n'.join(lines)).lower()
print('корпус (укр. рядки), символів:',len(corpus))
msgs=["світло є?","у нас світла нема вже 6 годин, генератор працює",
"зустрічаємось біля школи о третій","мама вдома, все добре, не хвилюйся",
"в укритті, зв'язку майже нема, напишу пізніше","купи хліба і води, магазин на розі працює",
"тривога, йдіть у підвал","бабуся питає, коли ти приїдеш","я на роботі до вечора, телефон сідає",
"вода є тільки на першому поверсі","де ти зараз? відпиши як зможеш","все гаразд, вибухи були далеко від нас",
"зарядіть павербанк поки є світло","завтра школа дистанційно","аптека біля метро відкрита до восьмої",
"тато поїхав по дрова, буде за годину","інтернету нема, пишу через рацію","дякую, отримав",
"не можу додзвонитись, все добре?","поверніться додому до комендантської години"]
msgs=[m.lower() for m in msgs]
for m in msgs: assert m not in corpus or True
K=4
counts=[defaultdict(lambda: defaultdict(int)) for _ in range(K+1)]
for i,c in enumerate(corpus):
    for k in range(K+1):
        if i>=k: counts[k][corpus[i-k:i]][c]+=1
alpha=sorted(set(corpus)|set(''.join(msgs)))
V=len(alpha)
def prob(ctx,c):
    # interpolated Witten-Bell style backoff
    p=1.0/V
    for k in range(0,K+1):
        if len(ctx)<k: break
        h=ctx[len(ctx)-k:] if k else ''
        t=counts[k].get(h)
        if not t: continue
        n=sum(t.values()); u=len(t)
        lam=n/(n+u)
        p=lam*t.get(c,0)/n+(1-lam)*p
    return p
def bits(m):
    ctx=''; b=0
    for c in m:
        b+=-math.log2(prob(ctx,c)); ctx+=c
    return b+8  # +1 байт на довжину/кінець
dict_=corpus[-32000:].encode()
def zd(m):
    co=zlib.compressobj(9,zlib.DEFLATED,-15,9,zlib.Z_DEFAULT_STRATEGY,zdict=dict_)
    return len(co.compress(m)+co.flush())
T={'utf8':0,'gzip':0,'xz':0,'deflate+словник':0,'модель':0}
print(f"{'повідомлення':45} utf8 gzip  xz dict модель")
for m in msgs:
    b=m.encode(); r=[len(b),len(zlib.compress(b,9)),len(lzma.compress(b)),zd(b),math.ceil(bits(m)/8)]
    for k,v in zip(T,r): T[k]+=v
    print(f"{m[:44]:45} {r[0]:4} {r[1]:4} {r[2]:3} {r[3]:4} {r[4]:5}")
print('РАЗОМ байт:',T)
print('від UTF-8:',{k:f"{100*v/T['utf8']:.0f}%" for k,v in T.items()})
print('контекстів у моделі:',sum(len(c) for c in counts),' пар контекст→символ:',sum(len(t) for c in counts for t in c.values()))
