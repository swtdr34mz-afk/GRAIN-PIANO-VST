"""The inside of GRAIN PIANO's grand (from FLUEGELSCHLAG's tools/design/action.py): the same 88 keys at night. A plate of dark titanium,
   strings of glass. Two pictures: "rest", and "lit" with light in every string; the plugin blends them key by key.
   python3 strings.py OUTDIR PERCENT SAMPLES [rest|lit ...]"""
import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import common as C; from common import *
out=sys.argv[1]; pct=int(sys.argv[2]); spp=int(sys.argv[3]); which=sys.argv[4:] or ['rest','lit']; ART=os.path.dirname(os.path.abspath(__file__))+'/fonts/'
s=C.reset(); N=88; W,H=14.0,14.0*344/1200; P=13.72/N; LASTD=68          # the last key with a damper
def X(i): return -13.72/2+P*(i+.5)
CY=(.0,.60,1.0)
glass=mat('glass',(.42,.62,.72),.16,.35,rvar=0,coat=1,emit=CY,es=.10); wglass=mat('wglass',(.30,.52,.66),.20,.45,.10,220,rvar=.03,coat=1,emit=CY,es=.07,cvar=.08)
steel=mat('steel',(.62,.68,.74),.22,1,rvar=.04); pin=mat('pin',(.30,.34,.39),.20,1,rvar=.05,cvar=.15); copper=wglass
plate=mat('plate',(.030,.042,.054),.36,1,.22,150,rvar=.05); plate2=mat('plate2',(.10,.135,.165),.25,1,.10,120,rvar=.03); brass=mat('brass',(.46,.56,.64),.18,1,rvar=.04)
spruce=mat('spruce',(.006,.009,.013),.45,.2,.05,90,coat=.25); maple=mat('maple',(.045,.060,.075),.34,.8,0,rvar=.04); mould=mat('mould',(.020,.028,.036),.35,.4,rvar=.04)
felt=mat('felt',(.30,.40,.47),.80,0,.45,170,sheen=.3,cvar=.08); under=mat('under',(.004,.05,.075),.8,0,.4,170); lac=mat('lac',(.006,.008,.010),.10,0,.01,3,.03,coat=1); dfelt=mat('dfelt',(.20,.27,.32),.9,0,.6,190,sheen=.3,cvar=.06); red=mat('red',(.004,.10,.15),.7,0,.5,160,emit=CY,es=.05)
dark=mat('dark',(.004,.005,.007),.6)
nstr=lambda i:1 if i<12 else 2 if i<23 else 3
wound=lambda i:i<26
AGR=-1.66; HIT=-1.00; DMP=-.36
def bridge(i): t=i/(N-1); return -.46+2.72*(1-t)**1.55
def strings(i):
    n=nstr(i); g=.040 if n==3 else .052; return [X(i)+(k-(n-1)/2)*g for k in range(n)]
rad=lambda i:max(.0062,.0215-.0006*i) if wound(i) else .0066-.000012*i
def wire(x,y0,z0,y1,z1,r,m,ns=8):
    v=Vector((0,y1-y0,z1-z0)); return link(lathe([(r,0),(r,v.length)],m,ns),'w',None,(x,y0,z0),(math.atan2(-v.y,v.z),0,0))
pinm=lathe([(.026,0),(.026,.20),(.022,.215),(.004,.217)],pin,14); coil=lathe([(.0,.0)]+[(.026+.010*(k%2),.004+.0085*k) for k in range(9)]+[(.0,.080)],steel,14); agm=lathe([(.030,0),(.030,.05),(.020,.06),(.020,.10),(.008,.115)],brass,14); hitch=lathe([(.016,0),(.016,.09),(.012,.10),(.003,.102)],steel,10)
S=[];hammers=[];dampers=[]
# hammer heads: felt round a wooden core, wide in the bass, narrow in the treble
def head(i):
    t=i/(N-1); r=.150-.052*t; h=.36-.12*t; bm=bmesh.new(); pts=[]
    for k in range(25):
        a=math.pi*(k/24); e=1.0; pts.append((r*math.cos(a)*(1-.10*math.sin(a)**6),-r*1.12*(1-math.sin(a)**.80)-0.0))
    prof=pts+[(-r*.62,-h),(r*.62,-h)]; w=.104/2
    L=[bm.verts.new((-w,y,z)) for y,z in prof]; R=[bm.verts.new((w,y,z)) for y,z in prof]; n=len(prof)
    bm.faces.new(L); bm.faces.new(R[::-1])
    for k in range(n): bm.faces.new((L[k],R[k],R[(k+1)%n],L[(k+1)%n]))
    me=bpy.data.meshes.new('h'); bm.to_mesh(me); bm.free(); me.materials.append(felt)
    for p in me.polygons: p.use_smooth=True
    try: me.set_sharp_from_angle(angle=math.radians(35))
    except Exception: pass
    return me,r,h
for i in range(N):
    x=X(i); br=bridge(i); j=lambda k:random.uniform(-k,k); xs=strings(i); m=wglass if wound(i) else glass; r=rad(i)*1.12
    for k,sx in enumerate(xs):
        py=-1.98-.27*k-(.13 if i%2 else 0); link(pinm,'pin',None,(sx+j(.004),py,.04),(j(.03),j(.03),j(3))); link(coil,'coil',None,(sx,py,.085),(0,0,j(3)))
        wire(sx,py,.13,AGR,.0,.0065,glass,6); S.append((i,wire(sx,AGR,0,br,0,r,m))); wire(sx,br,0,br+.42,-.10,.0065 if not wound(i) else r*.8,m,6); link(hitch,'hp',None,(sx,br+.43,-.17),(-.25,0,0))
    link(agm,'ag',None,(x,AGR,-.075))
    me,hr,hh=head(i); e=bpy.data.objects.new('h',None); C.sc.collection.objects.link(e); e.location=(x,HIT,0); hammers.append(e)
    link(me,'felt',None,(0,0,0),(j(.02),0,j(.02)),par=e); box(0,0,-hh*.62,.108,hr*1.25,hh*.55,under,.01,par=e); box(0,0,-hh*.98,.100,hr*.86,hh*.80,mould,.012,par=e); box(0,-.7,-hh*1.16,.040,1.5,.040,mould,.01,par=e)
    d=bpy.data.objects.new('d',None); C.sc.collection.objects.link(d); d.location=(x,DMP,0); dampers.append(d)
    if i<=LASTD: dl=.62-.26*i/LASTD; box(j(.002),dl/2-.10,.155,.112,dl,.150,lac,.020,(0,0,j(.008)),par=d); box(0,dl/2-.10,.045,.100,dl*.94,.075,dfelt,.012,par=d); box(0,dl/2-.10,.082,.106,dl*.96,.018,red,.004,par=d); link(lathe([(.011,0),(.011,.30),(.004,.305)],steel,8),'wire',None,(0,dl-.115,-.14),par=d)
# the plate: pin field, the bar before the strings, struts, the field behind the bridge
def curve_rail(fn,z,w,h,m,bev=.02,ov=2):
    bm=bmesh.new(); R=[]
    for k in range(-ov,N+ov):
        y=fn(min(max(k,0),N-1)); x=X(k); R.append([bm.verts.new((x,y+q[0]*w/2,z+q[1]*h/2)) for q in ((-1,-1),(-1,1),(1,1),(1,-1))])
    for p,q in zip(R,R[1:]):
        for c in range(4): bm.faces.new((p[c],p[(c+1)%4],q[(c+1)%4],q[c]))
    me=bpy.data.meshes.new('r'); bm.to_mesh(me); bm.free(); o=link(me,'rail',m,smooth=False); b=o.modifiers.new('b','BEVEL'); b.width=bev; b.segments=4; return o
box(0,-2.62,-.02,14.6,1.70,.12,plate,.02); box(0,AGR-.02,-.115,14.6,.17,.10,plate2,.03); box(0,-1.79,.012,14.6,.055,.055,red,.012)
curve_rail(bridge,-.055,.17,.10,maple,.02); curve_rail(lambda i:bridge(i)+.03,-.15,.26,.12,maple,.03)
HP=lambda i:bridge(i)+.32
END=lambda i:min(3.4,1.10+2.6*(1-i/(N-1))**1.15)
def field(f0,f1,z,m,n=6):       # the cast field behind the bridge
    bm=bmesh.new(); R=[]
    for k in range(-2,N+2):
        i=min(max(k,0),N-1); R.append([bm.verts.new((X(k),f0(i)+(f1(i)-f0(i))*q/n,z)) for q in range(n+1)])
    for p,q in zip(R,R[1:]):
        for c in range(n): bm.faces.new((p[c],q[c],q[c+1],p[c+1]))
    me=bpy.data.meshes.new('f'); bm.to_mesh(me); bm.free(); return link(me,'field',m)
fd=field(HP,END,-.13,plate); so=fd.modifiers.new('s','SOLIDIFY'); so.thickness=.10
def ring(x,y,r):      # round openings with a raised rim, the wood shows through
    h=bpy.data.objects.new('cut',lathe([(r,-.5),(r,.5)],plate2,64)); C.sc.collection.objects.link(h); h.location=(x,y,-.15); h.hide_render=True; h.display_type='WIRE'
    bo=fd.modifiers.new('b','BOOLEAN'); bo.operation='DIFFERENCE'; bo.object=h; bo.solver='EXACT'
    link(lathe([(r-.015,-.10),(r-.015,.02),(r+.01,.045),(r+.045,.045),(r+.075,.0),(r+.08,-.05)],plate2,64),'ring',None,(x,y,-.11))
at=lambda i,f:(X(i),HP(i)+(END(i)-HP(i))*f)
for i,f,r in ((29,.56,.27),(36.5,.52,.25),(49,.50,.25),(56.5,.50,.225),(71,.52,.215),(78.5,.52,.195),(84.6,.52,.165)): ring(*at(int(i),f),r)
curve_rail(lambda i:HP(i)+.16,-.075,.085,.10,plate2,.03); curve_rail(lambda i:END(i)-.07,-.06,.15,.14,plate2,.04)
for i in (22.5,42.5,64.5):
    x=-13.72/2+P*(i+.5); y1=END(int(i)); box(x,(AGR+y1)/2-.05,.225,.066,y1-AGR+.1,.120,plate2,.028); box(x,AGR-.10,.10,.095,.26,.30,plate2,.03); box(x,y1-.12,.05,.12,.30,.30,plate2,.04)
    for y in (AGR-.10,y1-.14): link(lathe([(.045,0),(.045,.03),(.036,.045),(.02,.045)],steel,6),'bolt',None,(x,y,.25 if y<0 else .20),(0,0,.3))
# cast letters
fo=bpy.data.fonts.load(ART+'Barlow-Bold.ttf')
def cast(t,i,f,size,rot=0,sp=1.25):
    c=bpy.data.curves.new('t','FONT'); c.body=t; c.font=fo; c.size=size; c.align_x='CENTER'; c.align_y='CENTER'; c.space_character=sp; c.extrude=.020; c.bevel_depth=.007; o=bpy.data.objects.new('t',c); C.sc.collection.objects.link(o); x,y=at(int(i),f); o.location=(x,y,-.112); o.rotation_euler=(0,0,rot); o.scale=(1,1.30,1); c.materials.append(plate2)
cast('SWTDR34MZ',14,.42,.135,-.125)
# the case: black lacquer, bent round the plate
curve_rail(lambda i:END(i)+.20,.12,.34,.80,lac,.06)
box(0,1.45,-.42,14.6,3.6,.05,spruce,0); field(lambda i:END(i)+.30,lambda i:END(i)+4.5,.30,dark); box(0,-1.1,-1.75,14.6,1.4,.05,dark,0); box(0,-.50,-1.05,14.6,.05,1.3,dark,0); box(0,-.44,-.30,14.6,.10,.16,lac,.02); box(0,5,-.9,20,8,.05,dark,0)
EL=math.radians(47); cam=bpy.data.cameras.new('c'); cam.type='ORTHO'; cam.ortho_scale=W; co=bpy.data.objects.new('c',cam); C.sc.collection.objects.link(co); C.sc.camera=co
mid=Vector((0,-.02,0)); co.location=mid+Vector((0,-math.cos(EL),math.sin(EL)))*20; co.rotation_euler=(math.radians(90)-EL,0,0)
world((.10,.16,.24),.04)
area((-6,-4,7),(-1,0,0),4,2,250,(.62,.84,1)); area((6,-5,5),(2,0,0),6,1.2,190,(.50,.78,1)); area((-3.5,6,4.5),(-1,.4,0),7,.8,170,(.35,.75,1)); area((0,-7,4),(0,-.8,0),15,1.0,110,(.72,.88,1)); area((-10,0,3),(0,0,0),3,2,170,(.55,.80,1)); area((10,1,3),(0,0,0),3,2,190,(.80,.90,1)); area((0,-1.7,1.6),(0,-1.1,-.6),14,.25,70,(.6,.85,1),False)
r=C.sc.render; r.resolution_x=2400; r.resolution_y=688; r.resolution_percentage=pct; C.sc.view_settings.exposure=float(os.environ.get('EXP','.25'))
for i in range(N): hammers[i].location.z=-.21; dampers[i].location.z=0
if len(which)>0:
    for n in which:
        for m,a,b in ((glass,.10,2.6),(wglass,.07,2.4)): m.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value=b if n=='lit' else a
        go(f'{out}/{n}.png',spp)
