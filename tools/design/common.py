import bpy, bmesh, math, random, sys, os
from mathutils import Vector
sc=None
def reset(seed=5):
    global sc; bpy.ops.wm.read_factory_settings(use_empty=True); random.seed(seed); sc=bpy.context.scene
    r=sc.render; r.engine='CYCLES'; sc.cycles.device='CPU'; sc.cycles.use_denoising=True; sc.cycles.max_bounces=6; sc.cycles.caustics_reflective=False; sc.cycles.caustics_refractive=False
    sc.view_settings.view_transform='AgX'; sc.view_settings.look='AgX - Medium High Contrast'; r.use_persistent_data=True; return sc
def mat(name,col,rough=.5,metal=0,bump=0,scale=40,rvar=.1,coat=0,stretch=None,emit=None,es=1,aniso=0,sheen=0,alpha=1,cvar=0):
    m=bpy.data.materials.new(name); m.use_nodes=True; nt=m.node_tree; b=nt.nodes['Principled BSDF']; L=nt.links.new
    b.inputs['Base Color'].default_value=(*col,1); b.inputs['Metallic'].default_value=metal; b.inputs['Roughness'].default_value=rough; b.inputs['Coat Weight'].default_value=coat; b.inputs['Coat Roughness'].default_value=.08; b.inputs['Anisotropic'].default_value=aniso; b.inputs['Alpha'].default_value=alpha
    if sheen: b.inputs['Sheen Weight'].default_value=sheen
    if emit: b.inputs['Emission Color'].default_value=(*emit,1); b.inputs['Emission Strength'].default_value=es
    tc=nt.nodes.new('ShaderNodeTexCoord'); mp=nt.nodes.new('ShaderNodeMapping'); L(tc.outputs['Object'],mp.inputs['Vector'])
    if stretch: mp.inputs['Scale'].default_value=stretch
    if rvar:
        n=nt.nodes.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value=2.5 if not stretch else 7; n.inputs['Detail'].default_value=7; L(mp.outputs[0],n.inputs['Vector'])
        r=nt.nodes.new('ShaderNodeMapRange'); r.inputs[1].default_value=.3; r.inputs[2].default_value=.7; r.inputs[3].default_value=max(.03,rough-rvar); r.inputs[4].default_value=rough+rvar; L(n.outputs['Fac'],r.inputs['Value']); L(r.outputs[0],b.inputs['Roughness'])
    if bump:
        n2=nt.nodes.new('ShaderNodeTexNoise'); n2.inputs['Scale'].default_value=scale; n2.inputs['Detail'].default_value=5; L(mp.outputs[0],n2.inputs['Vector'])
        bp=nt.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value=bump; bp.inputs['Distance'].default_value=.02; L(n2.outputs['Fac'],bp.inputs['Height']); L(bp.outputs[0],b.inputs['Normal'])
    if cvar:     # every part its own shade
        o=nt.nodes.new('ShaderNodeObjectInfo'); h=nt.nodes.new('ShaderNodeHueSaturation'); h.inputs['Color'].default_value=(*col,1); q=nt.nodes.new('ShaderNodeMapRange'); q.inputs[3].default_value=1-cvar; q.inputs[4].default_value=1+cvar; L(o.outputs['Random'],q.inputs['Value']); L(q.outputs[0],h.inputs['Value']); L(h.outputs[0],b.inputs['Base Color'])
    return m
def wood(name,a,b_,rough=.35,coat=.4,axis=1,s=1.0,cvar=0):
    m=mat(name,a,rough,0,.12,60,coat=coat); nt=m.node_tree; b=nt.nodes['Principled BSDF']; L=nt.links.new; tc=[n for n in nt.nodes if n.type=='TEX_COORD'][0]
    mp=nt.nodes.new('ShaderNodeMapping'); k=[6*s]*3; k[axis]=.4*s; mp.inputs['Scale'].default_value=k; L(tc.outputs['Object'],mp.inputs['Vector'])
    if cvar: o=nt.nodes.new('ShaderNodeObjectInfo'); L(o.outputs['Location'],mp.inputs['Location'])
    n=nt.nodes.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value=2.2; n.inputs['Detail'].default_value=10; n.inputs['Distortion'].default_value=1.0; L(mp.outputs[0],n.inputs['Vector'])
    c=nt.nodes.new('ShaderNodeValToRGB'); c.color_ramp.elements[0].position=.36; c.color_ramp.elements[0].color=(*a,1); c.color_ramp.elements[1].position=.66; c.color_ramp.elements[1].color=(*b_,1); L(n.outputs['Fac'],c.inputs['Fac']); L(c.outputs[0],b.inputs['Base Color']); return m
def turned(name,col,rough,an=.88,ring=95):
    m=mat(name,col,rough,1,rvar=0,aniso=an); nt=m.node_tree; b=nt.nodes['Principled BSDF']; L=nt.links.new
    t=nt.nodes.new('ShaderNodeTangent'); t.direction_type='RADIAL'; t.axis='Z'; L(t.outputs[0],b.inputs['Tangent']); tc=nt.nodes.new('ShaderNodeTexCoord'); sx=nt.nodes.new('ShaderNodeVectorMath'); sx.operation='MULTIPLY'; sx.inputs[1].default_value=(1,1,0); L(tc.outputs['Object'],sx.inputs[0]); l=nt.nodes.new('ShaderNodeVectorMath'); l.operation='LENGTH'; L(sx.outputs[0],l.inputs[0])
    n=nt.nodes.new('ShaderNodeTexNoise'); n.noise_dimensions='1D'; n.inputs['Scale'].default_value=ring; n.inputs['Detail'].default_value=3; L(l.outputs['Value'],n.inputs['W']); bp=nt.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value=.12; bp.inputs['Distance'].default_value=.002; L(n.outputs['Fac'],bp.inputs['Height']); L(bp.outputs[0],b.inputs['Normal']); return m
def link(me,name,m,loc=(0,0,0),rot=(0,0,0),smooth=False,par=None):
    o=bpy.data.objects.new(name,me); sc.collection.objects.link(o); o.location=loc; o.rotation_euler=rot
    if m and not me.materials: me.materials.append(m)
    if smooth:
        for p in me.polygons: p.use_smooth=True
    if par: o.parent=par
    return o
_mesh={}
def cube(w,d,h,m,bev=.01,key=None):
    k=(round(w,4),round(d,4),round(h,4),m.name,bev)
    if k in _mesh: return _mesh[k]
    bm=bmesh.new(); bmesh.ops.create_cube(bm,size=1)
    for v in bm.verts: v.co=Vector((v.co.x*w,v.co.y*d,v.co.z*h))
    if bev: bmesh.ops.bevel(bm,geom=bm.edges[:],offset=bev,segments=3,affect='EDGES',profile=.6)
    me=bpy.data.meshes.new('c'); bm.to_mesh(me); bm.free(); me.materials.append(m)
    for p in me.polygons: p.use_smooth=True
    try: me.set_sharp_from_angle(angle=math.radians(40))
    except Exception: pass
    _mesh[k]=me; return me
def box(x,y,z,w,d,h,m,bev=.01,rot=(0,0,0),par=None): return link(cube(w,d,h,m,bev),'box',None,(x,y,z),rot,par=par)
def lathe(prof,m,n=48,ms=None,sharp=35,flute=None):
    bm=bmesh.new(); R=[]
    for r,h in [(p[0],p[1]) for p in prof]:
        R.append([bm.verts.new(((r-(flute(i/n,h) if flute else 0))*math.cos(2*math.pi*i/n),(r-(flute(i/n,h) if flute else 0))*math.sin(2*math.pi*i/n),h)) for i in range(n)])
    for k,(p,q) in enumerate(zip(R,R[1:])):
        for i in range(n):
            f=bm.faces.new((p[i],p[(i+1)%n],q[(i+1)%n],q[i])); f.material_index=prof[k][2] if len(prof[k])>2 else 0
    bm.faces.new(R[-1]).material_index=prof[-1][2] if len(prof[-1])>2 else 0
    me=bpy.data.meshes.new('l'); bm.to_mesh(me); bm.free()
    for q in (ms or [m]): me.materials.append(q)
    for p in me.polygons: p.use_smooth=True
    try: me.set_sharp_from_angle(angle=math.radians(sharp))
    except Exception: pass
    return me
def area(loc,aim,sx,sy,p,col,glossy=True):
    l=bpy.data.lights.new('a','AREA'); l.shape='RECTANGLE'; l.size=sx; l.size_y=sy; l.energy=p; l.color=col; o=bpy.data.objects.new('a',l); sc.collection.objects.link(o); o.location=loc; o.rotation_euler=(Vector(aim)-Vector(loc)).to_track_quat('-Z','Y').to_euler(); o.visible_glossy=glossy; return o
def world(c,s):
    w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(*c,1); w.node_tree.nodes['Background'].inputs[1].default_value=s
def go(path,spp): sc.cycles.samples=spp; sc.render.filepath=path; bpy.ops.render.render(write_still=True)
