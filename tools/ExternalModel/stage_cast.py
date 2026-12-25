"""Stage a checked GakuResource character as a new Actors card, without replacing existing cards."""
from pathlib import Path
import argparse, json, re, shutil

def stage(job, converted, project, output):
    row=json.loads((job/'model.json').read_text('utf-8-sig'))['row']
    game=row['game'].upper()
    key=row['key']
    if not re.fullmatch('[a-z0-9_]{1,70}',key) or not key.startswith(game.lower()+'_'):
        raise ValueError('Invalid model key')
    profile=json.loads(Path(__file__).with_name('live_profiles.json').read_text('utf-8-sig'))[game]
    if game=='UMA' and (project/'Inputs'/'IrisGains.txt').exists():
        profile['liveEyeGpu']=True
    folder=converted/game
    target=output.resolve()/'ExternalModels'/key
    card=output.resolve()/'External'/(key+'.json')
    if target.exists() or card.exists():
        raise FileExistsError(key)
    # Cross-check the actual GLH1 payload against the current job, not just its game.
    from live_hair import pack
    import tempfile
    with tempfile.TemporaryDirectory(dir=converted) as tmp:
        check=Path(tmp)/'test.live'
        pack(game,job/'media',check,project/'Inputs')
        if check.read_bytes()!=(folder/(game+'.live')).read_bytes():
            raise ValueError('Different model reflection data')
    sources=[folder/(game+'.fbx'),folder/(game+'.live'),*folder.glob('*.png'),
             project/'HairBundles'/(game.lower()+'.hair'),job/'media'/'preview.png']
    if game=='UMA' and (folder/'source-report.json').is_file():
        sources.append(folder/'source-report.json')
    if not all(p.is_file() and p.stat().st_size for p in sources):
        raise ValueError('Incomplete model')
    target.mkdir(parents=True)
    for p in sources:
        shutil.copyfile(p,target/(game+'.hair' if p.suffix=='.hair' else p.name))
    preview=str(target/'preview.png')
    data=dict(profile,name=row['name'],game=game,costume=row['dress'],
              source=str(target/(game+'.fbx')),portrait=preview,full=preview)
    card.parent.mkdir(parents=True,exist_ok=True)
    with card.open('x',encoding='utf8') as f:
        json.dump(data,f,ensure_ascii=False,indent=2)
    print(card)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('job','converted','project','output'):
        parser.add_argument(name,type=Path)
    stage(**vars(parser.parse_args()))
