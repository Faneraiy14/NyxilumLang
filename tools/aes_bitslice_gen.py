#!/usr/bin/env python3
# Генератор розгорнутого бітслайс-AES у lib/sys/aesgcm.nx (_aesToPlanes, _aesFromPlanes, _aesRoundP, _aesLastP) і
# перевірка схеми S-блока Boyar-Peralta («A depth-16 circuit for the AES S-box», 2011) на всіх 256 входах проти
# S-блока FIPS-197 (обернений у GF(2^8) + афінне). Запуск: python3 tools/aes_bitslice_gen.py > /tmp/aes.nx
# (вивід вставляється в aesgcm.nx замість однойменних функцій; aead_cross.sh звіряє результат з OpenSSL).
import sys
CIRC = """
y14 = x3 ^ x5
y13 = x0 ^ x6
y9 = x0 ^ x3
y8 = x0 ^ x5
t0 = x1 ^ x2
y1 = t0 ^ x7
y4 = y1 ^ x3
y12 = y13 ^ y14
y2 = y1 ^ x0
y5 = y1 ^ x6
y3 = y5 ^ y8
t1 = x4 ^ y12
y15 = t1 ^ x5
y20 = t1 ^ x1
y6 = y15 ^ x7
y10 = y15 ^ t0
y11 = y20 ^ y9
y7 = x7 ^ y11
y17 = y10 ^ y11
y19 = y10 ^ y8
y16 = t0 ^ y11
y21 = y13 ^ y16
y18 = x0 ^ y16
t2 = y12 & y15
t3 = y3 & y6
t4 = t3 ^ t2
t5 = y4 & x7
t6 = t5 ^ t2
t7 = y13 & y16
t8 = y5 & y1
t9 = t8 ^ t7
t10 = y2 & y7
t11 = t10 ^ t7
t12 = y9 & y11
t13 = y14 & y17
t14 = t13 ^ t12
t15 = y8 & y10
t16 = t15 ^ t12
t17 = t4 ^ t14
t18 = t6 ^ t16
t19 = t9 ^ t14
t20 = t11 ^ t16
t21 = t17 ^ y20
t22 = t18 ^ y19
t23 = t19 ^ y21
t24 = t20 ^ y18
t25 = t21 ^ t22
t26 = t21 & t23
t27 = t24 ^ t26
t28 = t25 & t27
t29 = t28 ^ t22
t30 = t23 ^ t24
t31 = t22 ^ t26
t32 = t31 & t30
t33 = t32 ^ t24
t34 = t23 ^ t33
t35 = t27 ^ t33
t36 = t24 & t35
t37 = t36 ^ t34
t38 = t27 ^ t36
t39 = t29 & t38
t40 = t25 ^ t39
t41 = t40 ^ t37
t42 = t29 ^ t33
t43 = t29 ^ t40
t44 = t33 ^ t37
t45 = t42 ^ t41
z0 = t44 & y15
z1 = t37 & y6
z2 = t33 & x7
z3 = t43 & y16
z4 = t40 & y1
z5 = t29 & y7
z6 = t42 & y11
z7 = t45 & y17
z8 = t41 & y10
z9 = t44 & y12
z10 = t37 & y3
z11 = t33 & y4
z12 = t43 & y13
z13 = t40 & y5
z14 = t29 & y2
z15 = t42 & y9
z16 = t45 & y14
z17 = t41 & y8
t46 = z15 ^ z16
t47 = z10 ^ z11
t48 = z5 ^ z13
t49 = z9 ^ z10
t50 = z2 ^ z12
t51 = z2 ^ z5
t52 = z7 ^ z8
t53 = z0 ^ z3
t54 = z6 ^ z7
t55 = z16 ^ z17
t56 = z12 ^ t48
t57 = t50 ^ t53
t58 = z4 ^ t46
t59 = z3 ^ t54
t60 = t46 ^ t57
t61 = z14 ^ t57
t62 = t52 ^ t58
t63 = t49 ^ t58
t64 = z4 ^ t59
t65 = t61 ^ t62
t66 = z1 ^ t63
s0 = t59 ^ t63
s6 = t56 ^ ~t62
s7 = t48 ^ ~t60
t67 = t64 ^ t65
s3 = t53 ^ t66
s4 = t51 ^ t66
s5 = t47 ^ t65
s1 = t64 ^ ~s3
s2 = t55 ^ ~t67
"""
def gmul(a,b):
    r=0
    while b:
        if b&1: r^=a
        a<<=1
        if a&256: a^=0x11b
        b>>=1
    return r
def sbox(x):
    inv=0
    if x:
        for c in range(1,256):
            if gmul(x,c)==1: inv=c
    b=inv; s=0x63
    for i in range(8):
        bit=((b>>i)^(b>>((i+4)%8))^(b>>((i+5)%8))^(b>>((i+6)%8))^(b>>((i+7)%8)))&1
        s^=bit<<i
    return s
SB=[sbox(x) for x in range(256)]
assert SB[0]==0x63 and SB[1]==0x7c and SB[0x53]==0xed
M=(1<<256)-1
# bitsliced over all 256 values at once: plane j bit L = bit j of L
q=[sum(((L>>j)&1)<<L for L in range(256)) for j in range(8)]
env={'x%d'%i:q[7-i] for i in range(8)}
for line in CIRC.strip().splitlines():
    k,e=line.split('=',1)
    env[k.strip()]=eval(e,{},env)&M
out=[env['s%d'%(7-j)] for j in range(8)]
ok=all(sum(((out[j]>>L)&1)<<j for j in range(8))==SB[L] for L in range(256))
assert ok, "схема S-блока не збігається з FIPS-197"
print("S-блок: 256 з 256 входів збігаються з FIPS-197", file=sys.stderr)
circ = CIRC.strip().splitlines()
o=[]
o.append("// байти -> площини: q[j] біт L = біт j байта p[L] (8 слів по 8 байтів, кожне транспонується; розгорнуто)")
o.append("func _aesToPlanes(p: ptr<uint8>, q: ptr<uint64>) {")
for w in range(8):
    o.append("    var t%d = _aesTr8(_aesLoad64(p + %d))" % (w, 8*w))
for j in range(8):
    parts=[]
    for w in range(8):
        e="t%d" % w
        if j: e="(%s >> %d)" % (e, 8*j)
        e="(%s & 255)" % e
        if w: e="(%s << %d)" % (e, 8*w)
        parts.append(e)
    o.append("    q[%d] = %s" % (j, " | ".join(parts)))
o.append("}")
o.append("")
o.append("func _aesFromPlanes(q: ptr<uint64>, p: ptr<uint8>) {")
for j in range(8):
    o.append("    var q%d = q[%d]" % (j, j))
for w in range(8):
    parts=[]
    for j in range(8):
        e="q%d" % j
        if w: e="(%s >> %d)" % (e, 8*w)
        e="(%s & 255)" % e
        if j: e="(%s << %d)" % (e, 8*j)
        parts.append(e)
    o.append("    _aesStore64(p + %d, _aesTr8(%s))" % (8*w, " | ".join(parts)))
o.append("}")
planes = o
def body(mix):
    o=[]
    for i in range(8):
        o.append("    var x%d = q[%d]" % (i, 7-i))
    for line in circ:
        k,e=[s.strip() for s in line.split('=',1)]
        o.append("    var %s = %s" % (k,e))
    # after sbox: plane j = s(7-j)
    S1='0x0222022202220222'; S2='0x2000200020002000'; S3='0x0044004400440044'; S4='0x4400440044004400'; S5='0x0008000800080008'
    for j in range(8):
        x='s%d'%(7-j)
        o.append("    var p%d = (%s & 0x1111111111111111) | ((%s >> 4) & %s) | ((%s << 12) & %s) | ((%s >> 8) & %s) | ((%s << 8) & %s) | ((%s >> 12) & %s) | ((%s << 4) & ~0x777F777F777F777F)" % (j,x,x,S1,x,S2,x,S3,x,S4,x,S5,x))
    if mix:
        r1=lambda v: "(((%s >> 1) & 0x7777777777777777) | ((%s << 3) & ~0x7777777777777777))" % (v,v)
        r2=lambda v: "(((%s >> 2) & 0x3333333333333333) | ((%s << 2) & ~0x3333333333333333))" % (v,v)
        for j in range(8):
            o.append("    var m%d = p%d ^ %s" % (j,j,r1('p%d'%j)))
        extra={0:['m7'],1:['m0','m7'],2:['m1'],3:['m2','m7'],4:['m3','m7'],5:['m4'],6:['m5'],7:['m6']}
        for j in range(8):
            o.append("    q[%d] = p%d ^ m%d ^ %s ^ %s ^ rk[%d]" % (j,j,j,r2('m%d'%j),' ^ '.join(extra[j]),j))
    else:
        for j in range(8):
            o.append("    q[%d] = p%d ^ rk[%d]" % (j,j,j))
    return o
out=[]
out.append("// S-блок усіх 64 байтів: схема Boyar-Peralta (32 AND, 83 XOR/XNOR; «A depth-16 circuit for the AES S-box», 2011) -")
out.append("// та сама функція, що x^254 + афінне перетворення, звірена на всіх 256 входах. Раунд розгорнуто на локальних змінних")
out.append("// (згенеровано): SubBytes, ShiftRows, MixColumns (_aesShiftP, _aesMixP - ті самі маски) і ключ раунду rk")
out.append("func _aesRoundP(q: ptr<uint64>, rk: ptr<uint64>) {")
out+=body(True)
out.append("}")
out.append("")
out.append("// останній раунд: без MixColumns")
out.append("func _aesLastP(q: ptr<uint64>, rk: ptr<uint64>) {")
out+=body(False)
out.append("}")
print("\n".join(planes + [""] + out))
