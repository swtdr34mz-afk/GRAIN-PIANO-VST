"""The front of GRAIN PIANO (1 unit = 100 panel units; 12.8 x 8): black glass and dark steel round the window, light in the joints.
   Built like FLUEGELSCHLAG's front (tools/design/front.py there).   python3 front.py OUTDIR PERCENT SAMPLES panel|tube"""
import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import common as C; from common import *
out=sys.argv[1]; pct=int(sys.argv[2]); spp=int(sys.argv[3]); what=sys.argv[4]; D=os.path.dirname(os.path.abspath(__file__))+'/fonts/'
s=C.reset(8); W,H=12.8,8.0
U=lambda x,y:(x/100-W/2,H/2-y/100)
def lacquer(name,col=(.0045,.0058,.0075)):
    m=mat(name,col,.075,0,.006,1.3,.0,coat=1); b=m.node_tree.nodes['Principled BSDF']; b.inputs['Coat Roughness'].default_value=.03; b.inputs['Specular IOR Level'].default_value=.5; return m
lac=lacquer('lac',(.009,.012,.016)); lac2=lacquer('lac2',(.016,.021,.027)); well=mat('well',(.007,.0095,.0125),.40,0,.05,300,coat=.25); gap=mat('gap',(.001,.002,.003),.8)
steel=mat('steel',(.34,.40,.46),.20,1,.03,60,rvar=.05); ssat=mat('ssat',(.24,.29,.34),.32,1,.06,110,rvar=.06); chrome=mat('chrome',(.80,.88,.94),.10,1,rvar=.02)
CY=(0,.60,1.0); glow=mat('glow',(0,.1,.2),.5,rvar=0,emit=CY,es=1.7); faint=mat('faint',(0,.1,.2),.5,rvar=0,emit=CY,es=1.1)
fonts={}
def text(t,x,y,z,size,font,m,al='CENTER',sp=1.0,ext=0,bev=0,par=None):
    f=fonts.setdefault(font,bpy.data.fonts.load(D+font+'.ttf')); c=bpy.data.curves.new('t','FONT'); c.body=t; c.font=f; c.size=size; c.align_x=al; c.align_y='CENTER'; c.space_character=sp; c.extrude=ext; c.bevel_depth=bev; c.bevel_resolution=4
    o=bpy.data.objects.new('t',c); C.sc.collection.objects.link(o); o.location=(*U(x,y),z); c.materials.append(m); return o
def rr(x,y,w,h,r,n=12):
    ps=[]
    for cx,cy,a in ((x+w/2-r,y+h/2-r,0),(x-w/2+r,y+h/2-r,90),(x-w/2+r,y-h/2+r,180),(x+w/2-r,y-h/2+r,270)):
        for i in range(n+1): t=math.radians(a+90*i/n); ps.append((cx+r*math.cos(t),cy+r*math.sin(t)))
    return ps
def slab(outer,holes,z0,z1,m,r=.03):
    cu=bpy.data.curves.new('s','CURVE'); cu.dimensions='2D'; cu.fill_mode='BOTH'
    for ps in [outer]+holes:
        sp=cu.splines.new('POLY'); sp.points.add(len(ps)-1); sp.use_cyclic_u=True
        for p,q in zip(sp.points,ps): p.co=(q[0],q[1],0,1)
    cu.extrude=(z1-z0)/2-r; cu.bevel_depth=r; cu.bevel_resolution=6; cu.offset=-r
    o=bpy.data.objects.new('slab',cu); C.sc.collection.objects.link(o); o.location.z=(z0+z1)/2; cu.materials.append(m); return o
def prect(x,y,w,h,r): q=U(x+w/2,y+h/2); return rr(*q,w/100,h/100,r)

def frame(x,y,w,h,r,t,z0,z1,m): slab(prect(x,y,w,h,r),[prect(x+t,y+t,w-2*t,h-2*t,max(.01,r-t/100))],z0,z1,m,min(.022,t/250))
def light(x,y,w,h,r,z,t=1.2,m=None): slab(prect(x,y,w,h,r),[prect(x+t,y+t,w-2*t,h-2*t,max(.01,r-t/100))],z,z+.012,m or glow,.002)
WIN=(40,28,1200,344)
def screw(x,y):
    q=U(x,y); link(lathe([(.062,0),(.062,.018),(.050,.030),(.030,.030),(.030,.012),(.004,.012)],ssat,6*8),'sc',None,(*q,.06),(0,0,random.uniform(0,3)))
def panel():
    slab(rr(0,0,W+.3,H+.3,.02),[],-.5,-.2,gap,.02)
    slab(prect(0,0,1280,382,.02),[prect(WIN[0],WIN[1],WIN[2],WIN[3],.12)],-.3,.22,lac,.06)
    frame(WIN[0]-7,WIN[1]-7,WIN[2]+14,WIN[3]+14,.18,6,.15,.27,steel); light(WIN[0]-1.6,WIN[1]-1.6,WIN[2]+3.2,WIN[3]+3.2,.125,.17)
    box(0,U(0,384)[1],-.02,W,.012,.10,glow,0); box(0,U(0,440)[1],-.02,W,.012,.10,glow,0)
    slab(prect(0,386,1280,52,.02),[],-.2,.13,lac,.04)
    slab(prect(0,442,1280,358,.02),[],-.2,.06,lac2,.04)
    for x,w in ((40,250),(968,272)): frame(x-4,395-3,w+8,40,.07,3.4,.10,.19,steel); q=U(x+w/2,412); box(q[0],q[1],.10,w/100,.33,.05,gap,0)
    text('Grain Piano',640,411,.128,.53,'%s'%os.environ.get('SCRIPT','MrDafoe-Regular'),chrome,ext=.010,bev=.006)
    for x,y,w,h in ((30,498,976,286),(1022,456,228,328)):
        slab(prect(x,y,w,h,.08),[],.0,.066,well,.004); frame(x-3,y-3,w+6,h+6,.11,3,.04,.105,ssat)
    for x,y in ((14,456),(1266,456),(14,786),(1266,786)): screw(x,y)
def lights():
    world((.30,.45,.62),.05)
    area((-5,8,9),(0,0,0),4.2,1.6,300,(.85,.94,1)); area((8,6,6),(2,-1,0),1.6,5,90,(.55,.80,1)); area((-12,-3,4),(0,-2,0),2.5,7,170,(.70,.88,1)); area((0,-12,4),(0,-2,0),12,1.4,120,(.45,.75,1)); area((-4,-2,13),(-3,-2,0),7,5,330,(.80,.92,1),False); area((4.5,-1,12),(4,-1,0),5,5,120,(.5,.8,1),False)
    n=[area((0,0,16),(0,0,0),14,10,70,(.85,.94,1)),area((-6,7,11),(0,0,0),7,3,330,(.9,.96,1)),area((7,-5,10),(0,0,0),4,5,130,(.55,.8,1)),area((-11,3,2.5),(0,0,0),4,8,330,(.88,.95,1)),area((11,-6,2.5),(0,0,0),4,8,140,(.45,.75,1)),area((0,-11,3),(0,0,0),14,3,120,(.5,.8,1)),area((0,12,4),(0,0,0),14,2,200,(.92,.97,1))]
    c=bpy.data.collections.new('x')
    for o in C.sc.objects:
        if getattr(o.data,'materials',None) and any(m and m.name.split('.')[0] in ('steel','ssat','chrome') for m in o.data.materials): c.objects.link(o)
    for l in n: l.light_linking.receiver_collection=c
def camera(x,y,w,h,ppu):
    c=bpy.data.cameras.new('c'); c.type='ORTHO'; c.ortho_scale=max(w,h); o=bpy.data.objects.new('c',c); C.sc.collection.objects.link(o); C.sc.camera=o; o.location=(x,y,20); r=C.sc.render; r.resolution_x=round(w*ppu); r.resolution_y=round(h*ppu); r.resolution_percentage=pct
C.sc.view_settings.exposure=.25
if what=='panel': panel(); camera(0,0,W,H,200); lights(); go(f'{out}/panel.png',spp)
else:       # an empty tube of black glass between two sockets: 76 x 236 panel units, the glass 56 wide
    def lying(prof,m,y0): return link(lathe(prof,m,96),'t',None,(0,y0,.30),(-math.pi/2,0,0))
    ink=mat('ink',(.001,.0012,.0015),.05,0,rvar=0,coat=1); R=.28; L=1.96
    lying([(R*.4,0),(R,.0),(R,L),(R*.4,L)],ink,-L/2)
    for sgn in (-1,1):
        o=lying([(R*.5,-.02),(R*1.10,-.02),(R*1.16,.0),(R*1.16,.045),(R*1.10,.060),(R*1.08,.062),(R*1.08,.095),(R*1.0,.115),(R*.5,.115)],steel,sgn*(L/2-.01)); o.rotation_euler=(-math.pi/2*sgn,0,0)
    C.sc.render.film_transparent=True; C.sc.render.image_settings.color_mode='RGBA'; fl=box(0,0,-.05,30,30,.1,mat('floor',(.02,.02,.02),.5,rvar=0),0); fl.is_shadow_catcher=True
    area((-5,0,5),(0,0,0),1.1,16,70,(.9,.96,1)); area((6,0,3),(0,0,0),.7,16,60,(.4,.75,1)); camera(0,0,.76,2.36,400); lights(); go(f'{out}/tube.png',spp)
