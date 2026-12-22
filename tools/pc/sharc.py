# reads a sharcfb (shader archive): its programs and tables; used by link_model_build.py
import struct
def u(b,o):return struct.unpack_from('<I',b,o)[0]
def programs(b):
    o=0x18+u(b,0x14);bn=u(b,o+4);e=o+u(b,o);n=u(b,e+4);p=e+8;R=[]
    for _ in range(n):
        R.append((p,b[p:p+u(b,p)]));p+=u(b,p)
    return o,e,R,p
def tab(r,o):
    sz,n=u(r,o),u(r,o+4);p=o+8;L=[]
    for _ in range(n):L.append(r[p:p+u(r,p)]);p+=u(r,p)
    return sz,n,L
def info(r):
    nl=u(r,4)
    return r[:24]
