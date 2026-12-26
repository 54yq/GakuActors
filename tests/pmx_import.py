"""Offline PMX 2.x import/regression fixtures. No third party assets."""
import struct,sys,subprocess,json
from pathlib import Path
root=Path(sys.argv[1]).resolve()
models=root/'pmx-fixtures'
models.mkdir(exist_ok=True)
def make(utf,tex='',long_hair=False,shapes=None,upper_chain=None,aliases=None):
    b=bytearray()
    def put(fmt,*a): b.extend(struct.pack('<'+fmt,*a))
    def string(s):
        raw=s.encode('utf8' if utf else 'utf-16le');put('i',len(raw));b.extend(raw)
    put('4sf9B',b'PMX ',2.1 if utf else 2.0,8,utf,0,1,1,1,1,1,1)
    for t in ['测试模型','Test','','']:string(t)
    bones=[('下半身',0,9,0),('上半身',0,11,0),('首',0,14,0),('頭',0,15,0)]
    for side,x in [('左',1),('右',-1)]:
        bones.extend([(side+name,x*u,y,z) for name,u,y,z in [('腕',2,13,0),('ひじ',4,12,0),('手首',6,11,0),('足',1,8,0),('ひざ',1,5,-.1),('足首',1,1,0),('つま先',1,.5,-1)]])
    if long_hair:
        bones.extend([('hair_root_test',0,15,0),('hair_tip_test',0,2,1),('hair_detached',0,2,1)])
    if upper_chain:
        bones.extend([(upper_chain[0],0,12,0),(upper_chain[1],0,13,0)])
    put('i',3)
    for i,(x,y) in enumerate([(-1,13),(1,13),(0,16)]):
        joint=len(bones)-3+i if long_hair else 3
        if upper_chain and i<2:joint=len(bones)-2+i
        put('8fBBf',x,y,0,0,0,-1,.5,.5,0,joint,1)
    put('i3Bi',3,0,1,2,int(bool(tex)))
    if tex:string(tex)
    put('i',1);string('face');string('')
    put('4f7fB5fbbBBB',1,.5,.5,1,*([0]*7),1,*([0]*5),0 if tex else -1,-1,0,1,0)
    string('');put('ii',3,len(bones))
    for name,x,y,z in bones:
        parent=len(bones)-3 if name=='hair_tip_test' else -1
        if upper_chain and name in upper_chain:parent=1 if name==upper_chain[0] else len(bones)-2
        string((aliases or {}).get(name,name));string('');put('3fbiH3f',x,y,z,parent,0,0,0,0,0)
    if shapes is None:shapes=[('あ',3,1,[(0,.1)])]
    put('i',len(shapes))
    for name,panel,kind,items in shapes:
        string(name);string('');put('BBi',panel,kind,len(items))
        for index,value in items:
            if kind==1:put('B3f',index,0,value,0)
            else:put('bf',index,value)
    put('iiii',0,0,0,0)
    return b
def run(p,ok,save=False,morphs=1):
    r=subprocess.run([root/'GakuActors.Convert.exe','--pmx-library' if save else '--pmx-check',root/'External',p],capture_output=True)
    result=json.loads(r.stdout)
    assert (r.returncode==0)==ok,(r.returncode,result)
    if ok:assert result['game']=='PMX' and result['morphCount']==morphs,result
    return result
for utf in (False,True):
    f=models/f'测试{int(utf)}.pmx'
    f.write_bytes(make(utf))
    preview=root/'audit-only'
    audit=json.loads(subprocess.check_output([root/'GakuActors.Convert.exe','--pmx-audit',preview,f]))
    assert audit['game']=='PMX' and audit['result']=='checked' and not preview.exists()
    assert sum(b['corners'] for b in audit['bindings'])==3
    assert audit['weightedFallbackClusters']==audit['fallbackCornerInfluences']==0
    assert 'bindings' not in run(f,True)
    run(f,True,True)
    assert run(f,True,True)['result']=='existing'
    composite=models/f'group{int(utf)}.pmx'
    composite.write_bytes(make(utf,shapes=[
        ('A',3,1,[]),('あ',3,0,[(2,.5),(3,.25)]),('left',3,1,[(0,.1)]),
        ('nested',3,0,[(4,.5)]),('right',3,1,[(1,.1)]),
        ('上',1,1,[(0,.2)]),('下',4,1,[(1,-.2)])]))
    run(composite,True,morphs=2)
    for kind in ('cycle','missing','cancel'):
        group=[('blink',2,0,[(1,.5)]),('child',2,0,[(0 if kind=='cycle' else 2,1)])]
        if kind=='cancel':group.append(('leaf',2,1,[(0,.15),(0,-.15)]))
        composite.write_bytes(make(utf,shapes=group))
        run(composite,kind=='cancel',morphs=0)
    spine=models/f'spine{int(utf)}.pmx'
    for chain in [('上半身1','上半身2'),('上半身2','上半身3'),('上半身２','上半身３')]:
        spine.write_bytes(make(utf,upper_chain=chain))
        row=json.loads(subprocess.check_output([root/'GakuActors.Convert.exe','--pmx-audit',preview,spine]))
        linked={b['source']:b['target'] for b in row['bindings']}
        assert linked['Spine1']=='Spine1' and linked['Spine2']=='Spine2',linked
strand=models/'strand.pmx'
toe=models/'toe.pmx'
toe.write_bytes(make(True,aliases={'左つま先':'LeftToebase_','右つま先':'righttoebase'}))
run(toe,True)
toe.write_bytes(make(True,aliases={'左つま先':'LeftToeBase_helper'}))
assert 'Missing joint' in run(toe,False)['error']
strand.write_bytes(make(True,long_hair=True))
row=json.loads(subprocess.check_output([root/'GakuActors.Convert.exe','--pmx-audit',preview,strand]))
links={b['source']:b for b in row['bindings']}
assert links['hair_root_test']['method']=='swing',links
assert links['hair_tip_test']['target']==links['hair_root_test']['target'],links
assert links['hair_detached']['target']=='Head' and row['weightedFallbackClusters']==1,links
import struct,zlib
def chunk(tag,body):
    return struct.pack('>I',len(body))+tag+body+struct.pack('>I',zlib.crc32(tag+body))
(models/'测试.png').write_bytes(bytes.fromhex("89504e470d0a1a0a")+chunk(b'IHDR',struct.pack('>IIBBBBB',1,1,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(bytes([0,176,200,238])))+chunk(b'IEND',b''))
textured=models/'带贴图.pmx'
textured.write_bytes(make(True,'测试.png'))
item=run(textured,True,True)
atlas=models/'Tex'
atlas.mkdir(exist_ok=True)
(atlas/'skin.png').write_bytes((models/'测试.png').read_bytes())
stem=models/'stem.pmx'
stem.write_bytes(make(False,'skin'))
run(stem,True)
(models/'skin.png').write_bytes((models/'测试.png').read_bytes())
assert '不唯一' in run(stem,False)['error']
stem.write_bytes(make(True,'Tex/skin.png'))
run(stem,True)
(models/'skin.png').unlink()
for path in ('../skin','missing/skin','skin.jpg'):
    stem.write_bytes(make(True,path))
    run(stem,False)
manifest=json.loads((root/'External'/(item['id']+'.json')).read_text(encoding='utf8'))
for key in ('portrait','full'):
    assert Path(manifest[key]).read_bytes()[:8]==bytes.fromhex('89504e470d0a1a0a')
corrupt=models/'bad-texture.pmx'
corrupt.write_bytes(make(True,'bad.png'))
for end in (32,-10,-2):
    (models/'bad.png').write_bytes((models/'测试.png').read_bytes()[:end])
    run(corrupt,False)
before=set((root/'External').glob('*.json'))
run(corrupt,False,True)
assert before==set((root/'External').glob('*.json'))
for name,data in [('broken',b'PMX '),('escape',make(1,'../outside.png')),('missing',make(1,'no.png')),('truncated',make(1)[:-30])]:
    f=models/(name+'.pmx');f.write_bytes(data);run(f,False)
# A missing path in the FBX job-discovery pass must not swallow other rows.
batch=subprocess.run([root/'GakuActors.Convert.exe','--library',preview,
                      models/'deleted.fbx',models/'broken.pmx'],capture_output=True)
errors=[json.loads(line) for line in batch.stdout.splitlines()]
assert batch.returncode==1 and len(errors)==2 and all('error' in row for row in errors),errors
# Sidecars do not need a humanoid rig. A differently named owner stays untouched.
owner=models/'附件测试.pmx'
owner.write_bytes(make(True))
for slot in ('wings','stand'):
    owner.with_suffix('.'+slot+'.pmxpart').write_bytes(make(True).replace('下半身'.encode(),'非人形'.encode()))
item=run(owner,True,True)
assert item['meshCount']==3
for mask in range(4):
    assert (root/'External'/'Previews'/f"{item['id']}_parts{mask}.png").is_file()
assert run(textured,True)['meshCount']==1
owner.with_suffix('.stand.pmxpart').write_bytes(b'PMX ')
run(owner,False)
print('PMX encodings, grouped shapes, torso chains, repeat import, attachments, damaged assets and batch isolation passed')
