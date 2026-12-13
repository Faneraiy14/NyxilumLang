# Мінімальний асемблер .nxb (формат - nyxvm/BYTECODE.md) для структурного фазингу VM.
# Написав аудитор 13.12.2026 (знахідка: try у корутині нижче бази стеку -> від'ємний SP).
import struct
OPS = dict(LOAD_CONST=0,LOAD_VAR=1,STORE_VAR=2,ADD=3,SUB=4,MUL=5,DIV=6,MOD=7,EQ=8,NEQ=9,LT=10,LTE=11,GT=12,GTE=13,
 NOT=16,JUMP=23,JIF=24,CALL=25,RETURN=26,PRINT=27,LEN=49,ARRAY_NEW=50,ARRAY_GET=51,ARRAY_SET=52,STRUCT_NEW=53,STRUCT_GET=54,STRUCT_SET=55,
 CALL_NATIVE=56,CALL_METHOD=57,TRY=58,TRY_END=59,THROW=60,CLOSURE=61,CALL_VALUE=62,GET_GLOBAL=63,SET_GLOBAL=64,POP=65,HALT=66,GJ=67)
NARGS = {0:1,1:1,2:1,23:1,24:1,25:1,50:1,53:1,56:2,57:2,58:2,61:2,62:1,63:1,64:1,67:2}
class A:
    def __init__(s): s.code=bytearray(); s.consts=[]; s.funcs=[]; s.labels={}; s.fix=[]
    def const(s,c):
        s.consts.append(c); return len(s.consts)-1
    def str(s,t):
        b=t.encode(); return s.const(b'\x01'+struct.pack('<I',len(b))+b)
    def num(s,d): return s.const(b'\x02'+struct.pack('<d',d))
    def null(s): return s.const(b'\x00')
    def func(s,name,addr):  # addr may be label str
        i=len(s.consts); s.consts.append(('F',name,addr)); return i
    def lst(s,items):
        return s.const(b'\x06'+struct.pack('<I',len(items))+b''.join(struct.pack('<Bd',2,x) for x in items))
    def label(s,n): s.labels[n]=len(s.code)
    def op(s,name,*args):
        o=OPS[name]; s.code.append(o)
        assert len(args)==NARGS.get(o,0),(name,args)
        for a in args:
            if isinstance(a,str): s.fix.append((len(s.code),a)); a=0
            s.code+=struct.pack('<i',a)
    def raw(s,b): s.code+=bytes(b)
    def build(s,addfuncs=()):
        c=bytes(s.code)
        c=bytearray(c)
        for p,l in s.fix: struct.pack_into('<i',c,p,s.labels[l])
        out=b'NXB\0'+struct.pack('<HHI',1,2,68)+struct.pack('<I',len(c))+bytes(c)
        out+=struct.pack('<I',len(s.consts))
        for k in s.consts:
            if isinstance(k,tuple):
                _,name,addr=k
                if isinstance(addr,str): addr=s.labels[addr]
                nb=name.encode()
                out+=b'\x05\x01'+struct.pack('<I',len(nb))+nb+struct.pack('<i',addr)
            else: out+=k
        out+=struct.pack('<I',len(addfuncs))
        for nm,ad in addfuncs:
            nb=nm.encode(); out+=struct.pack('<I',len(nb))+nb+struct.pack('<i',ad)
        out+=struct.pack('<I',0)  # lines
        out+=struct.pack('<I',0)  # vars
        out+=struct.pack('<I',0)  # externs
        out+=struct.pack('<I',0)+struct.pack('<I',0) # files, filemap
        return out
