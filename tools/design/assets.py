"""Turns the renders into the plugin's pictures.   python3 assets.py RENDERDIR ../../res/gui      (renders: strings.py and front.py at 100 %)"""
import sys, os, random
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
src,out=sys.argv[1:3]; os.makedirs(out,exist_ok=True); K=2; X,Y,W,H=40,28,1200,344
panel=Image.open(f'{src}/panel.png').convert('RGB'); assert panel.size==(1280*K,800*K)
# traces of use on the deck and in the wells, never on a part: dust, a few hair-thin scratches
random.seed(4); wear=Image.new('L',panel.size,0); d=ImageDraw.Draw(wear)
for i in range(170):
    x,y=random.uniform(8,1272),random.uniform(446,794); r=random.choice((.5,.5,.6,.8,1.1)); d.ellipse((x*K-r,y*K-r,x*K+r,y*K+r),fill=random.randint(35,110))
for i in range(11):
    x,y=random.uniform(40,1200),random.uniform(500,780); L=random.uniform(10,40); a=random.uniform(-.4,.4); d.line((x*K,y*K,(x+L)*K,(y+a*L)*K),fill=random.randint(22,46),width=1)
wear=wear.filter(ImageFilter.GaussianBlur(.6)); panel=Image.composite(Image.new('RGB',panel.size,(170,190,204)),panel,wear.point(lambda v:int(v*.7)))
n=(490*K,388*K,790*K,438*K); a=np.asarray(panel.crop(n)).astype(float); lum=a.max(2,keepdims=True); f=np.clip((lum-34)/40,0,1)*(a.min(2,keepdims=True)>.6*lum)     # the name alone, a little nearer to the light (never the lacquer round it: that would be a box)
panel.paste(Image.fromarray((a*(1+.45*f)+6*f).clip(0,255).astype('uint8')),n[:2])
a=np.asarray(panel).astype(float); yy,xx=np.mgrid[0:800*K,0:1280*K]; e=np.minimum(np.minimum(xx,1280*K-1-xx),np.minimum(yy,800*K-1-yy))/K     # the outermost edge sinks into the dark: no stray glints in the corners
panel=Image.fromarray((a*np.clip((e-3)/7,0,1)[...,None]**1.5+(1-np.clip((e-3)/7,0,1)[...,None]**1.5)*np.minimum(a,(5,8,12))).clip(0,255).astype('uint8'))
panel.save(f'{out}/panel.jpg',quality=91,subsampling=0)
# the window: both pictures get the frame's corners and the shadow of its edge
frame=panel.crop((X*K,Y*K,(X+W)*K,(Y+H)*K)); m=Image.new('L',(W*K*2,H*K*2),0); ImageDraw.Draw(m).rounded_rectangle((0,0,W*K*2-1,H*K*2-1),12*K*2,fill=255); m=m.resize((W*K,H*K),Image.LANCZOS)
yy=np.arange(H*K)[:,None]/K; xx=np.arange(W*K)[None]/K
sh=(1-.8*np.exp(-yy/12))*(1-.6*np.exp(-xx/8))*(1-.5*np.exp(-(W-xx)/8))*(1-.5*np.exp(-(H-yy)/7))
for n in ('rest','lit'):
    a=np.asarray(Image.open(f'{src}/{n}.png').convert('RGB')).astype(float)*sh[...,None]
    if n=='rest': a=255*(a/255)**1.22*.80       # asleep: deeper, so that a played string stands out
    Image.composite(Image.fromarray(a.clip(0,255).astype('uint8')),frame,m).save(f'{out}/strings_{n}.jpg',quality=91,subsampling=0)
t=Image.open(f'{src}/tube.png'); k=t.width/76; a=np.asarray(t).astype(float).copy()
# the empty glass: black, a long thin light down its left, a fainter one on the right, both fading towards the sockets
v=(np.arange(t.height)+.5)/k; u=(np.arange(t.width)+.5)/k; q=(u-38)/28; ins=(np.abs(q)<1)[None]&((v>30)&(v<206))[:,None]
e=np.clip((v-31)/16,0,1)*np.clip((205-v)/16,0,1); e=(e*e*(3-2*e))[:,None]
g=np.exp(-((q+.56)/.085)**2)*.50+np.exp(-((q+.38)/.16)**2)*.13+np.exp(-((q-.70)/.05)**2)*.20; body=.020+.045*np.clip(1-q*q,0,1)**.5+.09*np.clip((np.abs(q)-.9)/.1,0,1)
c=((body[None]*(.6+.4*e)+g[None]*e)[...,None]*np.array((.80,.93,1.))*255); a[...,:3]=np.where(ins[...,None],c,a[...,:3]); a[...,3]=np.where(ins,255,a[...,3]); t=Image.fromarray(a.clip(0,255).astype('uint8'))
t.resize((t.width//2,t.height//2),Image.LANCZOS).save(f'{out}/tube.png')
