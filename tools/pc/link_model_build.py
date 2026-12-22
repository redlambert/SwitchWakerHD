# builds a custom Link model for the HD game from a GameCube Link.arc (docs/HANDOFF-link-look-custom-looks.md). Runs in /home/claude/s
# usage: python3 link_model_build.py <Link.arc> <out folder>  -> permanent_3d.pack, Link.bfres, island.json (parts.json "casual_only")
# a third argument, the model's parts.json, paints its "shades" (a spot always a darker shade of a part, link_model.h)
import sys,os
MODARC=sys.argv[1];OUT=sys.argv[2];PARTS=sys.argv[3] if len(sys.argv)>3 else None;os.makedirs(OUT,exist_ok=True)
import sys;sys.path.insert(0,'/home/claude/s')
import gc_ as G,glob,cv2,etcpak,subprocess
src=open('/home/claude/s/d.py').read().split("if __name__")[0];exec(src)
ns={};exec(open('/home/claude/s/t.py').read().split('imgs=[]')[0].split('exec(src)')[1],globals())
C='/home/claude/s/assets/clean_permanent_3d.pack'
bB=load(C);b=bytearray(bB)
FM=lambda x,n:dict(dic(x,0x20))[n]
W32=lambda p,v:b.__setitem__(slice(p,p+4),struct.pack('>I',v&0xffffffff))
# ---------- geometry (straight from the mod's own models)
import gcgeo
exec(open('/home/claude/s/v.py').read().split("if __name__=='__main__'")[0].split("from r import render")[1].split('def model')[0])
ARC=G.rarc(open(MODARC,'rb').read())
def align(a):
    while len(b)%a:b.append(0)
def put(e,x,name):
    q=e['vp'];n=len(x['p']);assert b[q+5]==1
    bl=rel(b,q+0x18);st=H(b,bl+0xc);buf=bytearray(st*n)
    al=rel(b,q+0x10);sk=e['sk'];col=e['D'].get('_c0');col=col and col[0][0]
    if sk:
        W=x['W'][:,:-1];assert abs(x['W'][:,-1]).max()==0
        o=np.argsort(-W,1,kind='stable')[:,:sk];ws=np.take_along_axis(W,o,1);lost=1-ws.sum(1);ws/=ws.sum(1,keepdims=True)
        if lost.max()>.001:print(' ',name,'verts simplified',(lost>.001).sum(),'of',n,'max weight dropped %.2f'%lost.max())
    for i in range(b[q+4]):
        a=al+12*i;nm=s(b,a);off=H(b,a+6);f=I(b,a+8);cn={0x811:3,0x813:4,0x80d:2}.get(f)
        assert nm in('_p0','_n0','_u0','_c0','_i0','_w0'),nm
        for j in range(n):
            if nm=='_i0':
                k=[int(z) for z in o[j]];k=[z if ws[j,r]>0 else k[0] for r,z in enumerate(k)];d=struct.pack('>%dI'%sk,*k)
            else:
                v={'_p0':x['p'],'_n0':x['n'],'_u0':x['u']}[nm][j][:cn] if nm in('_p0','_n0','_u0') else col if nm=='_c0' else ws[j]
                if nm=='_p0' and cn==4:v=list(v)+[1.0]
                if nm=='_n0' and cn==4:v=list(v)+[0.0]
                d=struct.pack('>%df'%cn,*v)
            buf[j*st+off:j*st+off+len(d)]=d
    align(0x100);dp=len(b);b.extend(buf);W32(bl+4,len(buf));W32(bl+0x14,dp-(bl+0x14));W32(q+8,n)
    L=rel(b,e['q']+0x24);ib=rel(b,L+0x14);T=x['t'].reshape(-1);d=struct.pack('>%dI'%len(T),*map(int,T));align(0x100);ip=len(b);b.extend(d)
    assert I(b,L+4)==9 and H(b,L+0xc)==1;W32(L+8,len(T));W32(ib+4,len(d));W32(ib+0x14,ip-(ib+0x14));sp=rel(b,L+0x10);W32(sp,0);W32(sp+4,len(T))
    if x.get('island'):k_=3*x['island'];ISLAND.append(dict(shape=name,offset=ip+4*(len(T)-k_),indices=k_,vertices=n))
    if not sk and not name.startswith('ear_8_'):   # a rigid part's box in its bone's space
        P=x['p'];bo=rel(b,e['q']+0x30);c=(P.min(0)+P.max(0))/2;ex=(P.max(0)-P.min(0))/2
        oc=np.array([fl(b,bo+12+4*i) for i in range(3)]);oe=np.array([fl(b,bo+24+4*i) for i in range(3)])
        for i in range(3):b[bo+12+4*i:bo+16+4*i]=struct.pack('>f',c[i]);b[bo+24+4*i:bo+28+4*i]=struct.pack('>f',ex[i])
        r=fl(b,e['q']+0x1c);grow=max(1,np.linalg.norm(ex)/max(np.linalg.norm(oe),1e-6),(np.linalg.norm(c-oc)+np.linalg.norm(ex))/max(np.linalg.norm(oe),1e-6))
        b[e['q']+0x1c:e['q']+0x20]=struct.pack('>f',r*grow)
def point(p,W=None):
    return dict(p=np.array([p]*3,float),n=np.array([[0,1,0]]*3,float),u=np.array([[.5,.5]]*3,float),W=W,t=np.array([[0,1,2]]))
def cat(a,c):
    o={k:np.concatenate([a[k],c[k]]) for k in 'pnu'};o['W']=None if a['W'] is None else np.concatenate([a['W'],c['W']]);o['t']=np.concatenate([a['t'],c['t']+len(a['p'])]);return o
hdname=lambda m:__import__('re').sub(r'\((\d+)\)$',r'_\1_',m)
report=[];ISLAND=[]
def HEROTEX(m):   # shapes drawn with the hero's clothes texture
    M_=dict(dic(bB,FM(bB,'cl')+0x18));return s(bB,rel(bB,M_[m]+0x28))=='linktexS3TC'
_t=G.tex(ARC['cl.bdl']);_k=[k for k in _t if k.startswith('linktexS3TC')][0];HERO_CLEAR=(_t[_k][4][...,3]<128)
if not HERO_CLEAR.any():HERO_CLEAR=None
for part in('cl','hands','katsura'):
    g=gcgeo.load(ARC[part+'.bdl']);p=FM(bB,part);W0,mp,ns,byname=world(bB,p);k=skl(bB,p);S=shapes(bB,p)
    sm={k[3][x][0]:i for i,x in enumerate(k[4][:k[1]])}
    par={k[3][i][0]:k[3][H(bB,k[3][i][1]+6)][0] if H(bB,k[3][i][1]+6)!=0xffff else None for i in k[3]}
    def smooth(nm):
        n0=nm
        while nm not in sm:nm=par[nm];assert nm,n0
        if nm!=n0:report.append('%s weights moved to %s'%(n0,nm))
        return sm[nm]
    conv={}
    bb=ARC[part+'.bdl'];m3=G.secs(bb)['MAT3'];mo=[G.U(bb,m3+12+4*i) for i in range(30)];CULL=[G.U(bb,m3+mo[4]+4*bb[m3+mo[0]+0x14c*G.S_(bb,m3+mo[1]+2*i)+1]) for i in range(len(g['matnames']))]
    for gs in g['shapes']:
        m=hdname(g['matnames'][gs['mat']]);assert m in S,m
        T=gs['T'][:,[0,2,1]]
        P,N=gs['P'],gs['N']
        conv.setdefault(m,[]).append(dict(cull=CULL[gs['mat']],src=g['matnames'][gs['mat']],P=P,N=N,U=gs['U'],T=T,Wt=gs['W'],joints=[g['names'][j] for w in gs['W'] for j,_ in w]))
    if part=='cl':   # HD's ear_8_ becomes a bending part, so it can carry the mod's hero-only set (hidden in the island clothes)
        e8=S['ear_8_'];e4=S['ear_4_'];vp8,vp4=e8['vp'],e4['vp'];col4=e4['D']['_c0'][0][0]
        b[vp8+4]=b[vp4+4];b[vp8+0xc]=3
        for f in(0x10,0x14):W32(vp8+f,rel(b,vp4+f)-(vp8+f))
        W32(rel(b,vp8+0x18)+0xc,(H(b,rel(b,vp4+0x18)+0xc)<<16)|H(b,rel(b,vp8+0x18)+0xe))
        b[e8['q']+0x16]=3
        S=shapes(b,p);S['ear_8_']['D']['_c0']=[np.array([col4])]
    built={}
    for m,e in S.items():
        if m not in conv:continue
        x=None
        for c in conv[m]:
            if e['sk']:
                Wm=np.zeros((len(c['P']),k[1]+1));back=np.zeros(len(c['P']),bool)
                for i,w in enumerate(c['Wt']):
                    for j,wt in w:
                        if g['names'][j]=='cl_back':back[i]=True;continue
                        Wm[i,smooth(g['names'][j])]+=wt
                assert not (back&(Wm.sum(1)>0)).any()
                y=dict(p=c['P'],n=c['N'],u=c['U'],W=Wm,t=c['T'],back=back)
                if c['cull']==0 and m!='sleeve':y['t']=np.concatenate([y['t'],y['t'][:,[0,2,1]]]);report.append('%s drawn from both sides, as in the mod'%c['src'])
            else:
                bn=k[3][e['bone']][0];assert set(c['joints'])=={bn},(m,bn,set(c['joints']))
                Mi=np.linalg.inv(W0[e['bone']]);Pl=(Mi@np.c_[c['P'],np.ones(len(c['P']))].T).T[:,:3];Nl=(Mi[:3,:3]@c['N'].T).T;Nl/=np.maximum(np.linalg.norm(Nl,axis=1,keepdims=True),1e-9)
                y=dict(p=Pl,n=Nl,u=c['U'],W=None,t=c['T'])
            if x is None:x=y
            else:
                bk=np.concatenate([x['back'],y['back']]) if 'back' in x else None;x=cat(x,y)
                if bk is not None:x['back']=bk
        built[m]=x
        if part=='cl' and HERO_CLEAR is not None and x['W'] is not None or (part=='cl' and HERO_CLEAR is not None and m not in('ear_8_',)):
            U=x['u'][x['t']];n_=12;bc=np.array([((i+.33)/n_,(j+.33)/n_) for i in range(n_) for j in range(n_-i)]);hh,ww=HERO_CLEAR.shape;f=np.zeros(len(U))
            for i,u in enumerate(U):
                q=u[0]+bc[:,:1]*(u[1]-u[0])+bc[:,1:]*(u[2]-u[0]);f[i]=HERO_CLEAR[np.clip((q[:,1]%1*hh).astype(int),0,hh-1),np.clip((q[:,0]%1*ww).astype(int),0,ww-1)].mean()
            if HEROTEX(m):
                assert ((f==0)|(f==1)).all(),(m,'mixed triangles')
                if (f==1).any():x['t']=np.concatenate([x['t'][f==0],x['t'][f==1]]);x['island']=int((f==1).sum());report.append('%s: %d triangles only for the island clothes'%(m,x['island']))
    # pieces the mod pins rigidly to cl_back: each piece follows the nearest body vertex's bones
    refs=[x for x in built.values() if 'back' in x]
    if refs:refP=np.concatenate([x['p'][~x['back']] for x in built.values() if 'back' in x]);refW=np.concatenate([x['W'][~x['back']] for x in built.values() if 'back' in x])
    for m,x in (built.items() if refs else []):
        if 'back' not in x or not x['back'].any():continue
        bad=x['back'];par_=list(range(len(bad)))
        def fd(i):
            while par_[i]!=i:par_[i]=par_[par_[i]];i=par_[i]
            return i
        for t in x['t']:
            for z_ in(1,2):
                if bad[t[0]] and bad[t[z_]]:par_[fd(t[z_])]=fd(t[0])
        key={}
        for i in np.where(bad)[0]:
            kk=tuple(np.round(x['p'][i],3));j=key.setdefault(kk,i)
            if j!=i:par_[fd(i)]=fd(j)
        comp={}
        for i in np.where(bad)[0]:comp.setdefault(fd(i),[]).append(i)
        for cpt in comp.values():
            c_=x['p'][cpt].mean(0);j=np.linalg.norm(refP-c_,axis=1).argmin();x['W'][cpt]=refW[j]
            report.append('%s: piece of %d vertices on cl_back now follows %s'%(m,len(cpt),'+'.join(k[3][k[4][z_]][0] for z_ in np.where(refW[j][:-1]>0)[0])))
    for m,e in S.items():
        if m not in built:
            put(e,point([0,0,0]),m);report.append('%s/%s emptied'%(part,m));continue
        x=built[m];fn=np.cross(x['p'][x['t'][:,1]]-x['p'][x['t'][:,0]],x['p'][x['t'][:,2]]-x['p'][x['t'][:,0]]);dt=(fn*x['n'][x['t']].mean(1)).sum(1)
        print(part,m,'verts',len(x['p']),'tris',len(x['t']),'outward %d%%'%(100*(dt>0).mean()))
        put(e,x,m)
        if part=='cl' and m=='ear_8_':   # its bone list: every bone its weights use
            used=sorted({k[4][z_] for z_ in np.where(x['W'][:,:-1].max(0)>0)[0]});align(4);lp=len(b);b.extend(struct.pack('>%dH'%len(used),*used));W32(e['q']+0x28,lp-(e['q']+0x28));b[e['q']+0x14:e['q']+0x16]=struct.pack('>H',len(used))
    W32(FM(b,part)+0x28,sum(I(b,e['vp']+8) for e in S.values()))
R=[fl(b,e['q']+0x1c) for e in shapes(bB,FM(bB,'cl')).values() if e['sk']];rmax=max(R)
for e in shapes(bB,FM(bB,'cl')).values():
    if e['sk']:b[e['q']+0x1c:e['q']+0x20]=struct.pack('>f',rmax)
q8=shapes(bB,FM(bB,'cl'))['ear_8_']['q'];bo=rel(b,q8+0x30);print('ear_8_ box before',[round(fl(b,bo+4*i),2) for i in range(12)],'radius',fl(b,q8+0x1c))
b[q8+0x1c:q8+0x20]=struct.pack('>f',rmax)
for i in range(3):b[bo+24+4*i:bo+28+4*i]=struct.pack('>f',150.0)
Mt=dict(dic(b,FM(b,'cl')+0x18));W32(Mt['ear_8_']+0x24,rel(b,Mt['ear_4_']+0x24)-(Mt['ear_8_']+0x24))
for r_ in sorted(set(report)):print(' note:',r_)
align(0x2000);W32(12,len(b))
# ---------- textures: mod's own art resized to HD's sizes, written in HD's exact surface layout
arc=ARC
TX={**G.tex(arc['katsura.bdl']),**G.tex(arc['hands.bdl']),**G.tex(arc['cl.bdl'])}
t=arc['linktexbci4.bti'];TX['linktexbci4']=(t[0],0,0,t[9],G.dec(t,G.U(t,28),t[0],G.S_(t,2),G.S_(t,4),G.U(t,12),t[9]));print('casual',TX['linktexbci4'][0],TX['linktexbci4'][4].shape)
T=dict(dic(b,0x24))
def order(w,h,bpp,macro,pitch):
    return np.array([[int.from_bytes(b'',"big") if 0 else ad(x,y,bpp,macro,pitch) for x in range(w)] for y in range(h)])
def ad(x,y,bpp,macro,pitch):
    B=bpp//8;e=pix(x,y,bpp)*B
    if not macro:return((x//8)+(pitch//8)*(y//8))*64*B+e
    pi=((y>>3)^(x>>3))&1;bk=(((y>>5)^(x>>3))&1)|2*(((y>>4)^(x>>4))&1);t=e+((x//32+(pitch//32)*(y//16))*32*16*B>>3)
    return bk<<9|pi<<8|(t&255)|((t&~255)<<3)
p2=lambda v:1<<max(0,(v-1).bit_length())
def layout(n):
    p=T[n]+4;v=[I(b,p+4*k) for k in range(16)];w,h,mc,f,sw=v[1],v[2],v[4],v[5],v[13];B=8 if f&0x3f in(0x31,0x34) else 16;o=[];off=0;ms=rel(b,T[n]+0xb4);im=rel(b,T[n]+0xb0)
    assert v[12]==4 and sw&0xffff==0
    macro=True
    for l in range(mc):
        bw,bh=max(1,(max(1,w>>l)+3)//4),max(1,(max(1,h>>l)+3)//4)
        if l==0:pt,ht=v[15],0;o.append((bw,bh,True,pt,im));continue
        pw,ph=p2(bw),p2(bh)
        if l>=(sw>>16):macro=False
        if macro:pt,ht=max(32,(pw+31)//32*32),max(16,(ph+15)//16*16)
        else:pt,ht=max(8,pw),max(8,ph)
        want=0 if l==1 else I(b,p+0x40+4*(l-1))
        if off!=want:print('OFFSET?',n,l,off,want)
        o.append((bw,bh,macro,pt,ms+off));off+=pt*ht*B
    if off!=v[10]:print('MIPSIZE?',n,off,v[10])
    return w,h,B,o
def enc(im,kind):
    h,w=im.shape[:2];H4,W4=(h+3)//4*4,(w+3)//4*4;im=np.pad(im,((0,H4-h),(0,W4-w),(0,0)),'edge')
    out=b''
    def bc4(ch):
        r=b''
        for y in range(0,H4,4):
            for x in range(0,W4,4):
                k=ch[y:y+4,x:x+4].reshape(-1).astype(int);a,z=k.max(),k.min()
                if a==z:r+=bytes([a,z])+b'\0'*6;continue
                P=np.array([a,z]+[((7-i)*a+i*z)/7 for i in range(1,7)]);id=np.abs(k[:,None]-P).argmin(1);q=0
                for i,j in enumerate(id):q|=int(j)<<3*i
                r+=bytes([a,z])+q.to_bytes(6,'little')
        return r
    if kind==5:
        x,y=bc4(im[...,0]),bc4(im[...,1]);return b''.join(x[i:i+8]+y[i:i+8] for i in range(0,len(x),8))
    def bc1():
        r=b'';q5=lambda c:(int(round(c[0]*31/255))<<11)|(int(round(c[1]*63/255))<<5)|int(round(c[2]*31/255));u=lambda c:np.array(G.c565(c)[:3],float)
        for y in range(0,H4,4):
            for x in range(0,W4,4):
                k=im[y:y+4,x:x+4,:3].reshape(-1,3).astype(float);best=None
                tm=im[y:y+4,x:x+4,3].reshape(-1)<128
                if kind==1 and tm.any():   # see-through texels: BC1's 3-colour mode, index 3 = transparent
                    op=k[~tm]
                    if not len(op):best=(0,0,0,[3]*16)
                    else:
                        m=op.mean(0);d=op-m;ax=np.linalg.svd(d,full_matrices=False)[2][0] if np.abs(d).max()>=1 else np.zeros(3);pr=d@ax
                        c0,c1=q5(np.clip(op[pr.argmin()],0,255)),q5(np.clip(op[pr.argmax()],0,255))
                        if c0>c1:c0,c1=c1,c0
                        A,Z=u(c0),u(c1);P=np.array([A,Z,(A+Z)/2]);id=((k[:,None]-P)**2).sum(2).argmin(1);id[tm]=3;best=(0,c0,c1,id)
                    _,c0,c1,id=best;r+=struct.pack('<HHI',c0,c1,sum(int(j)<<2*i for i,j in enumerate(id)));continue
                m=k.mean(0);d=k-m
                if np.abs(d).max()<1:
                    c=q5(m);c0,c1=(c,c-1) if c else (1,0);id=[0]*16 if c else [1]*16;best=(0,c0,c1,id)
                else:
                    ax=np.linalg.svd(d,full_matrices=False)[2][0];pr=d@ax;e0,e1=k[pr.argmax()],k[pr.argmin()]
                    for it in range(4):
                        c0,c1=q5(np.clip(e0,0,255)),q5(np.clip(e1,0,255))
                        if c0<c1:c0,c1=c1,c0
                        if c0==c1:c1=c1-1 if c1 else 0;c0=max(c0,1)
                        A,Z=u(c0),u(c1);P=np.array([A,Z,(2*A+Z)/3,(A+2*Z)/3]);D=((k[:,None]-P)**2).sum(2);id=D.argmin(1);er=D.min(1).sum()
                        if best is None or er<best[0]:best=(er,c0,c1,id)
                        w0=np.array([1,0,2/3,1/3])[id];M=np.stack([w0,1-w0],1)
                        if np.linalg.matrix_rank(M)<2:break
                        S=np.linalg.lstsq(M,k,rcond=None)[0];e0,e1=S
                _,c0,c1,id=best;r+=struct.pack('<HHI',c0,c1,sum(int(j)<<2*i for i,j in enumerate(id)))
        return r
    c=bc1()
    if kind==1:return c
    a=bc4(im[...,3]);return b''.join(a[i:i+8]+c[i:i+8] for i in range(0,len(c),8))
def shrink(im):
    h,w=im.shape[:2]
    if h>1:im=(im[0:h//2*2:2]+im[1:h//2*2:2])/2
    if w>1:im=(im[:,0:w//2*2:2]+im[:,1:w//2*2:2])/2
    return im
def write(n,im,kind):
    w,h,B,L=layout(n);im=im.astype(np.float32);a=im[...,3:];
    big=np.clip(cv2.resize(im,(w,h),interpolation=cv2.INTER_CUBIC if im.shape[0]>8 else cv2.INTER_NEAREST),0,255);cur=big.astype(float)
    for z_ in SHADES.get(n,[]):   # parts.json "shades": the spot in its one color, whole 4x4 blocks so BC1 keeps it
        x0,y0,x1,y1=[round(v*(w,h)[i%2]/z_['size'][i%2]) for i,v in enumerate(z_['area'])];assert not any(v%4 for v in(x0,y0,x1,y1)),z_
        cur[y0:y1,x0:x1,:3]=[int(z_['color'][i:i+2],16) for i in(0,2,4)];print(' shade',n,(x0,y0,x1,y1),z_['color'])
    pre=np.concatenate([cur[...,:3]*cur[...,3:],cur[...,3:]],2);pl=cur
    for l,(bw,bh,mac,pt,base) in enumerate(L):
        if l:
            pre=shrink(pre);pl=shrink(pl);al=pre[...,3:];cur=np.concatenate([np.where(al>1,pre[...,:3]/np.maximum(al,1),pl[...,:3]),al],2)
        x=np.clip(np.round(cur),0,255).astype(np.uint8)
        if kind==5:x=np.stack([x[...,0],x[...,3]],2)
        d=enc(x,kind)
        for y in range(bh):
            for X in range(bw):
                q=base+ad(X,y,B*8,mac,pt);i=(y*bw+X)*B;b[q:q+B]=d[i:i+B]
SHADES={}
if PARTS:
    import json
    for z_ in json.load(open(PARTS)).get('shades',[]):SHADES.setdefault(z_['texture'],[]).append(z_)
def fill(im):
    im=im.copy();al=im[...,3]<128
    if al.any():
        from scipy.ndimage import distance_transform_edt as ED
        j=ED(al,return_distances=False,return_indices=True);im[al]=im[j[0][al],j[1][al]];im[...,3]=255
    return im
if HERO_CLEAR is not None:x_=list(TX['linktexS3TC']);x_[4]=fill(x_[4]);TX['linktexS3TC']=tuple(x_)
jobs=[('linktexS3TC',1),('linktexbci4',3),('hitomi',3),('podAS3TC',1),('handsS3TC',1),('katsuraS3TC',1)]+[('mouthS3TC.%d'%i,1) for i in range(1,10)]+[('eyeh.%d'%i,5) for i in range(1,8)]+[('mayuh.%d'%i,3) for i in range(1,7)]
for n,k in jobs:
    write(n,TX[n][4],k)
    if n.startswith('mayuh'):W32(T[n]+0x18,0x433);W32(T[n]+0x88,0x00010203)
print('textures written',len(jobs))
# ---------- archives
def resarc(d,name,new):
    e,do,o=parse(d);n=struct.unpack(e+'H',d[0x1a:0x1c])[0];ent=[list(struct.unpack(e+'4I',d[0x20+16*i:0x30+16*i])) for i in range(n)];hd=bytearray(d[:do]);tgt=o[name][0]-do;out=bytearray()
    for i in sorted(range(n),key=lambda i:ent[i][2]):
        h_,a,x,y=ent[i];dat=new if x==tgt else d[do+x:do+y]
        while(len(out))%0x2000:out.append(0)
        ent[i][2]=len(out);out+=dat;ent[i][3]=len(out)
    for i in range(n):hd[0x20+16*i:0x30+16*i]=struct.pack(e+'4I',*ent[i])
    r=hd+out;r[8:12]=struct.pack(e+'I',len(r));return bytes(r)
d=open(C,'rb').read();szs=un(parse(d)[2]['Link.szs'][1])
assert resarc(szs,'Link.bfres',bB)==szs and resarc(d,'Link.szs',parse(d)[2]['Link.szs'][1])==d;print('archive rebuild of untouched original: byte-identical')
import sharc
def bend(f):
    o,e,R,end=sharc.programs(f);nm=lambda x:x[16:x.index(b'\0',16)].decode();P={nm(x):(p,x) for p,x in R};p8,x8=P['ear_8_'];x4=P['ear_4_'][1]
    assert sharc.u(x8,4)==sharc.u(x4,4)==7;new=x4[:16]+x8[16:23]+x4[23:];f=bytearray(f[:p8]+new+f[p8+len(x8):]);d_=len(new)-len(x8)
    f[8:12]=struct.pack('<I',sharc.u(f,8)+d_);f[e:e+4]=struct.pack('<I',sharc.u(f,e)+d_);f=bytes(f)
    o,e,R,end=sharc.programs(f);assert end==len(f)==sharc.u(f,8) and e+sharc.u(f,e)==len(f);assert [nm(x) for _,x in R]==list(P);return f
sh=parse(szs)[2]['cl.sharcfb'][1];assert resarc(szs,'cl.sharcfb',sh)==szs
import json
json.dump(dict(head=bytes(b[:64]).hex(),parts=ISLAND),open(OUT+'/island.json','w'),indent=1);print('island',ISLAND)
open('in.sarc','wb').write(resarc(resarc(szs,'cl.sharcfb',bend(sh)),'Link.bfres',bytes(b)));open(OUT+'/Link.bfres','wb').write(b);subprocess.check_call(['./yaz','in.sarc','out.szs'])
z=open('out.szs','rb').read();assert un(z)==open('in.sarc','rb').read();open(OUT+'/permanent_3d.pack','wb').write(resarc(d,'Link.szs',z));print('bfres',len(b),'szs',len(z))
