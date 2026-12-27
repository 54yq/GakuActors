"""Desktop source-job adapter with opt-in JSON progress events."""
import contextlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import uuid

HERE = Path(__file__).resolve().parent
KIT = HERE.parents[1]
ROOT = KIT.parent
sys.path.insert(0, str(HERE))
import wardrobe
from source_requirements import require_source


def read(path):
    return json.loads(path.read_text('utf-8-sig'))


@contextlib.contextmanager
def conversion_work(root):
    # Unity or its compiler may briefly keep files open after returning.
    # Cleanup must neither mask a conversion error nor invalidate a published card.
    work = tempfile.TemporaryDirectory(dir=root)
    try:
        yield Path(work.name)
    finally:
        for delay in (0, .25, .75, 1.5):
            if delay:
                time.sleep(delay)
            try:
                work.cleanup()
                break
            except OSError as exc:
                if not Path(work.name).exists():
                    break
                last_error = exc
        else:
            print(f'Actors cleanup pending: {work.name}: {last_error}', file=sys.stderr)


def existing(library, key, original, parts=None, digest=None):
    for path in library.glob('*.json'):
        if path.stat().st_size > 65536:
            continue
        try:
            row = read(path)
        except (ValueError, OSError):
            continue
        if not isinstance(row, dict):
            continue
        if parts:
            if row.get('game','').upper() != 'SCSP':
                continue
            saved = row.get('outfit')
            if not saved and row.get('originalSource'):
                try:
                    saved = wardrobe.selection(Path(row['originalSource']).parent.parent)
                except (ValueError, OSError, KeyError):
                    continue
            if original and not saved and not row.get('originalSource') and not row.get('outfit'):
                if wardrobe.matches_legacy(path.stem, row, parts, original.parent.parent, library.parent):
                    saved = parts
            if saved != parts:
                continue
            if digest:
                source = Path(row.get('source',''))
                if not source.is_file() or not all(source.with_suffix(s).is_file() for s in ('.live','.hair')):
                    continue
                if wardrobe.card_revision(row,library,parts)!=digest:
                    continue
        if parts or path.stem == key or row.get('jobKey') == key or row.get('source') == str(original):
            if not re.fullmatch('[A-Za-z0-9_-]{1,64}', path.stem):
                raise ValueError('Invalid existing card key')
            return path, row
    target = library/(key+'.json')
    if digest and target.exists():
        target=library/('scsp_rev_'+wardrobe.token(parts)+'_'+digest[:12]+'.json')
        if target.exists():
            target=library/(target.stem+'_'+uuid.uuid4().hex[:8]+'.json')
        return target, {}
    if parts and target.exists():
        target = library/('scsp_look_'+wardrobe.token(parts)+'.json')
        if target.exists():
            raise ValueError('角色卡标识已占用，请检查 '+str(target))
    return target, {}


def publish(library, job, parts=None, runtime=False):
    meta = read(job/'model.json')['row']
    game, key = meta['game'].upper(), meta['key']
    if game not in ('SCSP','UMA','CGSS','MLTD') or not re.fullmatch(game.lower()+'_[a-z0-9_]{1,59}', key):
        raise ValueError('Invalid game or model key')
    require_source(job, game)
    original = job/'media'/(game+'.fbx')
    library.mkdir(parents=True, exist_ok=True)
    assembled = parts is not None
    digest = None
    if game == 'SCSP' and not assembled:
        parts = wardrobe.selection(job)
        if parts:
            if parts.get('dress'):
                record=wardrobe.outfits(library).get('scsp_'+Path(parts['dress']).stem,{})
                if record.get('revision') and set(record['plan'])==set(parts.values()):
                    digest=wardrobe.revision(job)
            wardrobe.store(library, job, parts, digest)
            if not all(k in parts for k in wardrobe.REQUIRED):
                labels = '、'.join(wardrobe.LABEL.get(k,'配饰') for k in parts)
                return dict(result='part', part=labels, name=meta['name'])
    card, old = existing(library, key, original, parts, digest)
    attachments = {}
    if game=='UMA' and (job/'source-unity').is_dir():
        import uma_parts
        attachments = uma_parts.attachments(job)
    # Only refresh cards produced by this importer for the exact same job key.
    upgrade = (attachments and old.get('game') == game and old.get('jobKey') == key and old.get('conversion') == 2
               and old.get('umaAttachments') != attachments)
    if old and not upgrade and old.get('source') != str(original):
        source = Path(old['source'])
        if source.is_file() and all(source.with_suffix(s).is_file() for s in ('.live','.hair')):
            if parts and parts.get('acce9') and old.get('importMode') == 'direct' and source.resolve().parent.parent == (library.parent/'ExternalModels').resolve():
                import facewear
                facewear.prepare(job, source, parts)
            return dict(old, id=card.stem, result='existing')
        raise ValueError('已有同名卡缺少配套资源，请检查 '+str(card))
    previous = card.read_bytes() if old else None
    portable = (KIT/'Templates').is_dir()
    config = {} if portable else read(KIT/'settings.json')
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    from convert_cast import convert
    with conversion_work(work) as base:
        os.environ.update(TMP=str(base), TEMP=str(base))
        args = SimpleNamespace(work=base, templates=KIT/'Templates' if portable else None,
            unity=None if portable else Path(config['unity']), target=KIT/'target.json', rig=KIT/'external_rig.exe',
            pose=KIT/'external_pose.exe', replay=KIT/'replay.json',
            frame=sorted(KIT.glob('pose-*.jsonl')))
        # Some installations carry independently versioned profile verifiers.
        # Keep other games on their installed verification pair.
        if game == 'SCSP' and all((KIT/n).is_file() for n in ('scsp_rig.exe','scsp_pose.exe')):
            args.rig, args.pose = KIT/'scsp_rig.exe', KIT/'scsp_pose.exe'
        if len(args.frame)<2:
            raise ValueError('缺少多姿势验收数据')
        def progress(step, label):
            if os.environ.get('GAKUACTORS_IMPORT_PROGRESS') == '1':
                print(json.dumps(dict(progress=label,step=step)),file=sys.__stdout__,flush=True)
        args.progress = progress
        convert(job, args)
        progress(96, '检查最终模型')
        row = read(base/'staged'/'External'/(key+'.json'))
        src = Path(row['source'])
        plain_face = None
        if game == 'SCSP' and parts and parts.get('acce9'):
            import facewear
            if facewear.prepare(job, src, parts):
                actor = wardrobe.identify(parts['head'])[1]
                plain_face = src.parent/(actor+'_face_00_col.png')
                original_pixels = plain_face.read_bytes()
        if game == 'SCSP':
            from scsp_materials import pack
            pack(job, src.with_suffix('.scsp'), row, parts)
        elif game in ('MLTD', 'CGSS', 'UMA'):
            from source_outline import pack as pack_outline
            pack_outline(job, src, game)
        # A material packer can bake costume colours into the staging
        # atlas. Keep the unadorned version for the unchecked wardrobe slot.
        if plain_face and plain_face.read_bytes() != original_pixels:
            plain_face.write_bytes(original_pixels)
        if upgrade:
            # Retain the user's display name and appearance controls during a mesh-only upgrade.
            for field in row.keys() - {'source', 'portrait', 'full', 'game', 'scspFaceShadeOn'}:
                if field in old:
                    row[field] = old[field]
        if attachments:
            uma_parts.verify(src, attachments)
            row['umaAttachments'] = attachments
        check = subprocess.run([ROOT/'GakuActors.Convert.exe','--check',library,src],
            capture_output=True, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        info = json.loads(check.stdout)
        if info['game'] != game:
            raise ValueError('Profile mismatch')
        verification, = base.glob('*/verification')
        for name in ('passed.json','dynamics.json','rig.log'):
            shutil.copyfile(verification/name,src.parent/name)
        target = library.parent/'ExternalModels'/(card.stem+'_'+uuid.uuid4().hex[:10])
        target.parent.mkdir(exist_ok=True)
        for field in ('source','portrait','full'):
            row[field] = str(target/Path(row[field]).name)
        for field in ('meshCount','morphCount','bindCount','fallbackClusters','dynamicClusters','axes'):
            row[field] = info[field]
        row.update(jobKey=key, originalSource=str(original), conversion=2,
                   importMode='direct')
        if parts:
            row.update(outfit=parts, costume=wardrobe.description(parts))
            if digest:
                row['outfitRevision']=digest
                if card.stem.startswith('scsp_rev_'):
                    row['costume']+=' · 更新版'
            if assembled:
                row.pop('originalSource')
                if runtime:
                    row['wardrobeRuntime'] = True
        draft = base/'card.json'
        draft.write_text(json.dumps({**old, **row}, ensure_ascii=False, indent=2),'utf-8')
        if previous is not None:
            if card.read_bytes()!=previous:
                raise ValueError('导入期间卡片已更改')
            (src.parent/'previous-card.json').write_bytes(previous)
        progress(99, '保存角色卡')
        src.parent.rename(target)
        try:
            if previous is None:
                draft.rename(card)
            else:
                draft.replace(card)
        except OSError:
            target.rename(src.parent)
            raise
        return dict(row, id=card.stem, result='indexed')


def compose(library, request):
    parts=request['parts']
    if parts.get('dress') and not request.get('runtime') and not request.get('cross'):
        key='scsp_'+Path(parts['dress']).stem
        plan=wardrobe.outfits(library).get(key,{})
        if (plan.get('revision') and set(plan['plan'])==set(parts.values())
                and wardrobe.identify(parts.get('head',''))[1]==request['actor']):
            card,row=existing(library,key,None,parts,plan['revision'])
            if row:
                return dict(row,id=card.stem,result='existing')
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        job = Path(tmp)
        parts = request['parts']
        wardrobe.assemble(library, request['actor'], parts, job, request.get('cross', False))
        return publish(library, job, parts, runtime=request.get('runtime') is True)


def provider_command(library, script, *args):
    root=wardrobe.provider(library)
    python=Path.home()/'AppData/Local/Programs/Python/Python312/python.exe'
    if not python.is_file():
        raise ValueError('没有找到下载器的 Python 3.12')
    process=subprocess.run([str(python),'-B','-X','utf8',str(root/script),*args],cwd=root,
        capture_output=True,encoding='utf8',errors='replace',
        creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0),timeout=900)
    if not process.stdout.strip():
        raise ValueError('下载器没有返回结果 '+process.stderr.strip()[-170:])
    result=json.loads(process.stdout.splitlines()[-1])
    if process.returncode or result.get('error'):
        raise ValueError(result.get('error') or process.stderr.strip()[-170:])
    return result


def complete(library, key):
    record = wardrobe.outfits(library).get(key)
    if not re.fullmatch(r'scsp_m_dress_[a-z0-9_]{1,46}',key) or not record:
        raise ValueError('找不到完整的原套装清单')
    plan = record['plan']
    parts = {wardrobe.identify(p)[0]:p for p in plan}
    actor = wardrobe.identify(parts['head'])[1]
    if len(parts)!=len(plan) or 'scsp_'+Path(parts['dress']).stem!=key:
        raise ValueError('套装清单冲突')
    digest=record.get('revision')
    card, old = existing(library, key, None, parts, digest)
    if old and digest:
        cache=library.parent/'Wardrobe'
        token=wardrobe.token(parts)
        if not any(wardrobe.cache_valid(cache/name,parts,digest)
                   for name in (token+'-'+digest[:16],token)):
            original=Path(old.get('originalSource') or '')
            if original.is_absolute() and not str(original).startswith('\\\\') and wardrobe.cache_valid(original.parent.parent,parts,digest):
                wardrobe.store(library,original.parent.parent,parts,digest)
                return dict(old,id=card.stem,result='repaired')
            old={}
    if old:
        source = Path(old['source'])
        if source.is_file() and all(source.with_suffix(s).is_file() for s in ('.live','.hair')):
            return dict(old, id=card.stem, result='existing')
        raise ValueError('已有同名卡缺少配套资源，请检查 '+str(card))
    sources = {} if digest else wardrobe.inventory(library)[1]
    if all((actor,p) in sources for p in plan):
        return compose(library, dict(actor=actor,parts=parts))
    root = wardrobe.provider(library)
    job = Path(provider_command(library,'actors_import.py','--complete-outfit',key)['job']).resolve()
    if job.parent!=(root/'data/jobs').resolve() or wardrobe.selection(job)!=parts:
        raise ValueError('下载内容与套装清单不一致')
    if digest and wardrobe.revision(job)!=digest:
        raise ValueError('资源已变化，请重新检查套装')
    if digest and card.is_file():
        wardrobe.store(library,job,parts,digest)
        return dict(read(card),id=card.stem,result='repaired')
    return publish(library,job)


def imported_dresses(library):
    keys=set()
    for path in library.glob('*.json'):
        try:
            if path.stat().st_size>65536:
                continue
            row=read(path)
            if row.get('game','').upper()!='SCSP':
                continue
            parts=row.get('outfit') or {}
            key='scsp_'+Path(parts['dress']).stem if parts.get('dress') else row.get('jobKey') or path.stem
            if re.fullmatch(r'scsp_m_dress_[a-z0-9_]{1,46}',key):
                keys.add(key)
        except (ValueError,OSError,AttributeError,TypeError):
            continue
    return sorted(keys)


def sync_outfits(library):
    def step(label,n):
        print(json.dumps(dict(progress=label,step=n)),file=sys.__stdout__,flush=True)
    step('检查闪耀色彩资源版本…',2)
    try:
        refresh=provider_command(library,'model_sync.py','--sync')
    except (OSError,ValueError,subprocess.SubprocessError) as exc:
        refresh=dict(warning='更新失败，使用本地清单',error=str(exc))
    plans=wardrobe.outfits(library)
    if not plans:
        raise ValueError('套装清单不可用，原卡均已保留')
    keys=imported_dresses(library)
    report=dict(catalog=refresh,items={})
    added=failed=skipped=warnings=repaired=0
    for i,key in enumerate(keys):
        if key not in plans:
            report['items'][key]=dict(status='无唯一完整套装')
            skipped+=1
            continue
        step(f'检查 {key[13:]}　{i+1}/{len(keys)}',5+90*i//len(keys))
        try:
            result=complete(library,key)
            notes=result.get('materialWarnings',[])
            report['items'][key]=dict(status=result['result'],card=result['id'],materials=notes)
            added+=result['result']=='indexed'
            repaired+=result['result']=='repaired'
            warnings+=bool(notes)
        except Exception as exc:
            report['items'][key]=dict(status='失败',error=str(exc))
            failed+=1
    summary=f'检查 {len(keys)} 套 · 新增 {added} 张 · 无明确搭配 {skipped} 套'
    if repaired:
        summary+=f' · 修复缓存 {repaired} 套'
    if failed:
        summary+=f' · 失败 {failed} 套'
    if warnings:
        summary+=f' · 材质待确认 {warnings} 套'
    if refresh.get('warning'):
        summary+=' · '+refresh['warning']
    report['summary']=summary
    folder=library.parent/'OutfitReports'
    folder.mkdir(exist_ok=True)
    name=time.strftime('%Y%m%d-%H%M%S')+'-'+uuid.uuid4().hex[:6]+'.json'
    (folder/name).write_text(json.dumps(report,ensure_ascii=False,indent=2),'utf8')
    return dict(summary=summary,failed=failed+bool(warnings)+bool(refresh.get('warning')))


if __name__ == '__main__':
    library, job = map(Path,sys.argv[1:3])
    try:
        with contextlib.redirect_stdout(sys.stderr):
            if sys.argv[2] == '--wardrobe':
                result = list(wardrobe.inventory(library)[0].values())
            elif sys.argv[2] == '--sync-outfits':
                result = sync_outfits(library)
            elif sys.argv[2] == '--complete':
                result = complete(library, sys.argv[3])
            elif sys.argv[2] == '--compose':
                result = compose(library, json.loads(sys.argv[3]))
            else:
                result = publish(library,job)
        print(json.dumps(result))
    except Exception as exc:
        print(json.dumps(dict(source=str(job), error='源模型适配失败 '+str(exc))))
        sys.exit(3)
