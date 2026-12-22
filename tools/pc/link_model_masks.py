# makes a content mod's link-masks folder: the author's own mask PNGs, copied as they are, and parts.json from metadata.txt
# usage: python3 pack_masks.py <mod folder with metadata.txt + color_masks> <model id> <model name> <out link-masks folder>
import sys,os,re,json,shutil
import numpy as np
from PIL import Image
src,mid,name,out=sys.argv[1:5]
meta={'hero':[],'casual':[]};cur=None
for l in open(src+'/metadata.txt',encoding='utf-8',errors='replace'):
    m=re.match(r'^(\w+):\s*$',l)
    if m:cur={'hero_custom_colors':'hero','casual_custom_colors':'casual'}.get(m[1]);continue
    m=re.match(r'^\s+(\S[^:]*):\s*(?:0x)?([0-9A-Fa-f]{6})\s*$',l)
    if m and cur:meta[cur].append({'name':m[1],'color':m[2].upper()})
    elif l.strip() and not l[0].isspace():cur=None
files=os.listdir(src+'/color_masks');os.makedirs(out,exist_ok=True)
masks={};px=lambda f:np.array(Image.open(src+'/color_masks/'+f).convert('RGBA'))
def add(tex,pre,parts):
    for p in parts:
        f=pre+p['name']+'.png'
        if f in files:masks.setdefault(tex,[]).append({'part':p['name'],'file':f});shutil.copyfile(src+'/color_masks/'+f,out+'/'+f)
add('linktexS3TC','hero_',meta['hero']);add('linktexbci4','casual_',meta['casual'])
for tex,a in(('hitomi','hitomi'),('handsS3TC','hands')):   # one texture for both clothes: the two outfits' masks must agree
    add(tex,a+'_hero_',meta['hero'])
    H={f[len(a)+6:] for f in files if f.startswith(a+'_hero_')};C={f[len(a)+8:] for f in files if f.startswith(a+'_casual_')}
    assert H==C,(H,C)
    for f in H:assert (px(a+'_hero_'+f)==px(a+'_casual_'+f)).all(),f
used={m['file'] for v in masks.values() for m in v}
assert used|{f for f in files if f.startswith(('hitomi_casual_','hands_casual_'))}==set(files),set(files)-used
json.dump({'format':1,'id':mid,'name':name,'clothes':meta,'masks':masks},open(out+'/parts.json','w'),indent=1)
print(name,len(meta['hero']),'hero parts',len(meta['casual']),'casual parts',len(used),'masks')
