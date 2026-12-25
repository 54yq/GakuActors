"""Batch convert GakuResource export folders to isolated Actors staging folders."""
import argparse, json, os, shutil, subprocess, sys
from pathlib import Path
from live_surface import prepare
from live_hair import pack
from check_surface import check
from stage_cast import stage
from source_requirements import require_source

TOOLS=Path(__file__).resolve().parent

def convert(job, args):
    row=json.loads((job/'model.json').read_text('utf-8-sig'))['row']
    game=row['game'].upper()
    if game not in ('SCSP','MLTD','CGSS','UMA'):
        raise ValueError(game)
    source=job/'media'
    require_source(job, game)
    if not (source/'preview.png').is_file():
        raise ValueError('Incomplete export '+str(job))
    # One fresh project per input. No other character can supply a missing texture.
    import tempfile
    work=Path(tempfile.mkdtemp(prefix=game+'-',dir=args.work))
    print(job,work,flush=True)
    env=dict(os.environ,TMP=str(work),TEMP=str(work))
    def run(name,*cmd):
        with (work/(name+'.log')).open('wb') as log:
            subprocess.run(list(map(str,cmd)),check=True,cwd=work,env=env,stdout=log,
                           stderr=subprocess.STDOUT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    notify = getattr(args, 'progress', lambda *_: None)
    notify(8, '准备贴图与材质')
    raw=work/'raw'/game
    raw.mkdir(parents=True)
    for p in source.glob('*.png'):
        shutil.copyfile(p,raw/p.name)
    project=work/'Unity'
    prepare(raw.parent,job/'source',project)
    settings=project/'ProjectSettings'
    settings.mkdir()
    (settings/'ProjectVersion.txt').write_text('m_EditorVersion: 6000.0.77f1\n',encoding='ascii')
    notify(25, '转换模型与面部表情')
    converted=work/'converted'
    from source_job import convert as read_source
    read_source(job,converted/game,game)
    # Native Unity bundles, already readable by UnityPy. Never substitute
    # another character if the matching source package is unavailable.
    face_source=job/'source-unity'
    if game in ('UMA','CGSS') and face_source.is_dir():
        from source_face import extract_highlights
        def single(pattern):
            files=list(face_source.glob(pattern))
            if len(files)!=1:raise ValueError(f'Expected one {pattern} in {face_source}')
            return files[0]
        bundle=single('pfb_chr*' if game=='UMA' else '3d_chara_head_*.unity3d')
        if game=='UMA':
            texture=single('mtl_chr*_eye*')
            if texture.stem.removesuffix('_eye')!=bundle.stem.replace('pfb_','mtl_',1):
                raise ValueError('Mismatched UMA eye material')
            extract_highlights(texture,converted/game,project/'Inputs')
    notify(48, '生成光照与反射数据')
    pack(game,raw,converted/game/(game+'.live'),project/'Inputs')
    if getattr(args,'templates',None):
        from portable_surface import fill
        notify(55, '写入角色材质与反射贴图')
        fill(project,game,args.templates)
    else:
        notify(55, 'Unity 正在构建材质')
        run('editor',args.unity,'-batchmode','-nographics','-quit','-projectPath',project,
            '-executeMethod','BuildLiveHair.Build','-logFile',work/'build.log')
    notify(75, '回读并检查材质')
    check(project)
    fitted=converted/game/(game+'.fbx')
    notify(82, '验证骨骼、口型与动作')
    if args.pose:
        from verify_cast import verify
        reports=verify([fitted],args.rig,args.target,args.pose,args.frame,args.replay,work/'verification',
                       source_parts=job/'parts.json' if game=='UMA' else None)
        if reports[0]['profile']!=game:
            raise ValueError('Converted skeleton differs from job profile')
    else:
        run('rig',args.rig,args.target,fitted)
    notify(93, '整理模型与角色卡')
    stage(job,converted,project,args.work/'staged')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--direct',action='store_true',help='Use original model jobs without opening any Blender FBX')
    for key in ('work','unity','target','rig'):
        parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--pose',type=Path,help='external_pose executable')
    parser.add_argument('--replay',type=Path,help='captured live face curves')
    parser.add_argument('--frame',type=Path,action='append',help='repeat to check several captured poses')
    parser.add_argument('jobs',nargs='+',type=Path)
    args=parser.parse_args()
    checks=(args.pose,args.replay,args.frame)
    if any(checks) and not all(checks):
        parser.error('--pose, --replay and at least one --frame are required together')
    if args.pose:
        args.pose=args.pose.resolve(strict=True)
        args.replay=args.replay.resolve(strict=True)
        args.frame=[f.resolve(strict=True) for f in args.frame]
    for name in ('unity','target','rig'):
        setattr(args,name,getattr(args,name).resolve(strict=True))
    args.work=args.work.resolve()
    args.work.mkdir(parents=True,exist_ok=True)
    failed=[]
    for job in args.jobs:
        try:
            convert(job.resolve(),args)
        except Exception as exc:
            print(job,repr(exc),file=sys.stderr)
            failed.append(job)
    sys.exit(int(bool(failed)))
