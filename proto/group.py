#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
# Messung Phase 1: Gruppierung nach Dateityp, Blockgroesse, solid.
#   group.py ORDNER   (ORDNER/sysfiles = Testdaten, ORDNER/alz4.dylib =
#   cc -O2 -shared -fPIC -Iproto -o alz4.dylib proto/alz4.c)
import ctypes,os,struct,sys,collections
S=sys.argv[1]
l=ctypes.CDLL('/opt/homebrew/lib/liblz4.dylib'); own=ctypes.CDLL(S+'/alz4.dylib')
own.alz4_pack.restype=ctypes.c_long; own.alz4_pack.argtypes=[ctypes.c_char_p,ctypes.c_long,ctypes.c_char_p,ctypes.c_long,ctypes.c_char_p]
for f in ('LZ4_createStream','LZ4_createStreamHC'): getattr(l,f).restype=ctypes.c_void_p
fs=l.LZ4_createStream(); hs=l.LZ4_createStreamHC()
o=ctypes.create_string_buffer(2<<20); w=ctypes.create_string_buffer(16384)
files=[]
root=S+'/sysfiles'
for r,ds,fn in os.walk(root):
    ds.sort(key=str.lower)
    for f in sorted(fn,key=str.lower):
        p=os.path.join(r,f); files.append((os.path.relpath(p,root),open(p,'rb').read()))
def typ(p,d):
    e=os.path.splitext(p)[1].lower()
    if d[:4]==b'\0\0\3\xf3': return 'exe'
    if e=='.info' or d[:2]==b'\xe3\x10': return 'info'
    if d[:4]==b'FORM': return 'iff-'+d[8:12].decode('latin1')
    if e in('.guide','.txt','.readme','.doc','.html','.rexx') : return 'text'
    t=d[:2000]
    if t and sum(c<9 or 13<c<32 for c in t)==0: return 'text'
    return 'z'+e
c=collections.Counter()
for p,d in files: c[typ(p,d)]+=len(d)
print('Typen:',', '.join('%s %.1fMB'%(k,v/1e6) for k,v in c.most_common(12)))
def join(fl): return b''.join(b'\xaa\2\0\0\0\0\0\1\0\0\0\x30'+b'\1\0'+struct.pack('>H',len(p))+bytes(8)+b'\0\0\x45\xe7\0\0\4\x38\0\0'+bytes(6)+struct.pack('>I',len(d))+p.encode('latin1')+d+bytes(24) for p,d in fl)
orders={
 'Ordner (jetzt)':files,
 'Typ im Ordner':sorted(files,key=lambda x:(os.path.dirname(x[0]).lower(),typ(*x),x[0].lower())),
 'Typ global':sorted(files,key=lambda x:(typ(*x),x[0].lower())),
 'Typ+Name global':sorted(files,key=lambda x:(typ(*x),os.path.basename(x[0]).lower())),
}
def fast(b): 
    n=own.alz4_pack(b,len(b),o,len(b)-1,w); return n or len(b)
def lz(b): return min(len(b),l.LZ4_compress_default(b,o,len(b),2<<20))
def hc(b,v=3): return min(len(b),l.LZ4_compress_HC(b,o,len(b),2<<20,v))
def solid(d,bs,h):
    t=0
    for i in range(0,len(d),bs):
        b=d[i:i+bs]; dic=d[max(0,i-65536):i]
        if h: l.LZ4_resetStreamHC_fast(ctypes.c_void_p(hs),3); l.LZ4_loadDictHC(ctypes.c_void_p(hs),dic,len(dic)); n=l.LZ4_compress_HC_continue(ctypes.c_void_p(hs),b,o,len(b),2<<20)
        else: l.LZ4_loadDict(ctypes.c_void_p(fs),dic,len(dic)); n=l.LZ4_compress_fast_continue(ctypes.c_void_p(fs),b,o,len(b),2<<20,1)
        t+=min(n,len(b))
    return t
def blk(d,bs,f): return sum(f(d[i:i+bs]) for i in range(0,len(d),bs))
T=sum(len(d) for p,d in files)
print('%-17s'%'Reihenfolge',' eig32 eig64 | lz32 lz64 lz128 lz256 lzSolid | hc32 hc64 hc128 hc256 hcSolid')
for n,fl in orders.items():
    d=join(fl); k=1024
    v=[blk(d,32*k,fast),blk(d,64*k,fast)]+[blk(d,x*k,lz) for x in(32,64,128,256)]+[solid(d,32*k,0)]+[blk(d,x*k,hc) for x in(32,64,128,256)]+[solid(d,32*k,1)]
    print('%-17s'%n,' '.join('%5.1f'%(100*x/T) for x in v))
