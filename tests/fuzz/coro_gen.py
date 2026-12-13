#!/usr/bin/env python3
"""Генератор випадкових .nxb з корутинами (вкладені coroutine/resume/yield/wait, TRY/TRY_END/THROW,
   «зайві» POP нижче бази, CALL/RETURN, ARRAY_NEW) - диференційне порівняння nyxvm-nx з C nyxvm + ASan.
   python3 coro_gen.py ПОЧАТОК КІНЕЦЬ ТЕКА  (аудит 13.12.2026; на коді до 84efb82 ловить ASan-помилки)"""
import sys, random
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nxb_asm import *
def gen(seed, path):
    R=random.Random(seed)
    a=A()
    k0=a.num(7.0); k1=a.num(3.0); kco=a.str("coroutine"); kres=a.str("resume"); kyl=a.str("yield"); kwt=a.str("wait"); kdone=a.str("coDone")
    nf=4
    kf=[a.func("f%d"%i,"f%d"%i) for i in range(nf)]
    for fi in range(nf):
        a.label("f%d"%fi)
        n=R.randint(6,40)
        if fi==0:
            for _ in range(R.randint(0,14)): a.op("LOAD_CONST",k0)
            for sl in range(3):
                a.op("LOAD_CONST",kf[R.randint(1,nf-1)]); a.op("CALL_NATIVE",kco,1); a.op("STORE_VAR",sl)
        elif fi<nf-1:
            if R.random()<0.7:
                a.op("LOAD_CONST",kf[R.randint(fi+1,nf-1)]); a.op("CALL_NATIVE",kco,1); a.op("STORE_VAR",0)
        pending=[]
        for i in range(n):
            for p in list(pending):
                if R.random()<0.2:
                    a.label(p); pending.remove(p)
                    if R.random()<0.5: a.op("LOAD_CONST",k1)
            r=R.random()
            if fi==0:
                w=[("res",30),("pop",12),("try",10),("tend",6),("thr",4),("push",12),("print",6),("call",4),("arr",3)]
            else:
                w=[("yield",16),("pop",22),("try",12),("tend",6),("thr",4),("push",10),("res",8),("wait",3),("call",3),("ret",2),("arr",3)]
            tot=sum(x for _,x in w); r=R.random()*tot; ch=None
            for nm,x in w:
                r-=x
                if r<=0: ch=nm; break
            if ch=="res" and fi==0 and R.random()<0.8:
                l="m%d_%d"%(i,seed); a.op("TRY",l,6); a.op("LOAD_VAR",R.randint(0,2)); a.op("CALL_NATIVE",kres,1); a.op("TRY_END"); a.label(l)
            elif ch=="res": a.op("LOAD_VAR",R.randint(0,2)); a.op("CALL_NATIVE",kres,1)
            elif ch=="pop": a.op("POP")
            elif ch=="try":
                l="c%d_%d_%d"%(fi,i,seed); pending.append(l); a.op("TRY",l,R.randint(0,6))
            elif ch=="tend": a.op("TRY_END")
            elif ch=="thr": a.op("LOAD_CONST",k0); a.op("THROW")
            elif ch=="push": a.op("LOAD_CONST",R.choice([k0,k1]))
            elif ch=="print": a.op("PRINT")
            elif ch=="yield": a.op("CALL_NATIVE",kyl,0)
            elif ch=="wait": a.op("LOAD_CONST",k1); a.op("CALL_NATIVE",kwt,1)
            elif ch=="call" and fi<nf-1: a.op("CALL","f%d"%R.randint(fi+1,nf-1))
            elif ch=="ret": a.op("RETURN")
            elif ch=="arr": a.op("ARRAY_NEW",R.randint(0,3))
        for p in pending:
            a.label(p)
        if fi==0:
            a.op("LOAD_CONST",k0); a.op("PRINT"); a.op("HALT")
        else:
            a.op("LOAD_CONST",k0); a.op("RETURN")
    open(path,"wb").write(a.build())
if __name__=="__main__":
    for s in range(int(sys.argv[1]), int(sys.argv[2])): gen(s, "%s/%d.nxb" % (sys.argv[3], s))
