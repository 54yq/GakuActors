"""Validate a paired native/offline run and create a local, static contact sheet."""
from pathlib import Path
import argparse
import json
import hashlib
from html import escape


def report(root, runs):
    pages, rows = [], []
    for run in runs:
        folder = root / run
        result = json.loads((folder/'comparison.json').read_bytes())
        keys = json.loads((folder/'keys.json').read_bytes())
        frames = result['frames']
        if len(frames) != len(keys) or len(keys) != 9:
            raise ValueError('incomplete sequence')
        title = escape(run)
        meta = folder/'model.json'
        name = escape(json.loads(meta.read_bytes())['file']) if meta.exists() else ''
        pages.append(f'<section id="{title}"><h2>{title}　{name}</h2>'
                     f'<a href="{title}/comparison.json">矩阵和分区数据</a> · '
                     f'<a href="{title}/keys.vmd">VMD</a>')
        for n, frame in enumerate(frames):
            prefix = f'{title}/{n}'
            src = folder/f'{n}.txt'
            lines = src.read_text('ascii').splitlines()
            sec, bones, morphs, materials = lines[0].split()
            b, m, s = map(int, (bones, morphs, materials))
            if (abs(float(sec)*30-n)>.001 or frame['frame']!=n or keys[n]['frame']!=n or
                    len(lines)!=b+s+2 or b!=len(result['roles']) or not frame['shared']):
                raise ValueError(prefix)
            values = list(map(float, lines[b+1].split()))
            if len(values)!=m or any(abs(values[int(k)]-v)>.0001 for k,v in keys[n]['morphs'].items()):
                raise ValueError('expression mismatch')
            for name in (f'{n}.bmp', f'actors{n}.png'):
                if not (folder/name).is_file():
                    raise FileNotFoundError(name)
            worst = max(frame['parts'], key=lambda p:p['sameRestMm']['rms'])
            delta = max(p['diffuseMaxDelta'] for p in frame['parts'])
            rot = max(p['rotationMaxAbs'] for p in frame['shared'].values())
            fit, control = frame['motionMm']['rms'], frame['sameRestMm']['rms']
            rows.append(dict(run=run, frame=n, bones=b, morphs=m, materials=s,
                             shared=len(frame['shared']), rotation=rot, diffuse=delta,
                             motionMm=fit, sameRestMm=control, rawSHA256=hashlib.sha256(src.read_bytes()).hexdigest()))
            label = '、'.join(f'{k} {v:.2f}' for k,v in frame.get('morphs',{}).items()) or '无表情轨'
            pages.append(f'<article><h3><a href="{prefix}.txt">帧 {n}</a>　{escape(label)}</h3>'
                         f'<div><img src="{prefix}.bmp" alt="MMD"><img src="{title}/actors{n}.png" alt="Actors"></div>'
                         f'<p>位移 RMS {fit:.3f} mm　同静止姿态 {control:.3f} mm　'
                         f'共同骨骼 {len(frame["shared"])}　旋转分量最大差 {rot:.3g}　漫反射最大差 {delta:.3g}</p>'
                         f'<p>同姿态差异最大分区　{escape(worst["name"])}　{worst["sameRestMm"]["rms"]:.3f} mm</p></article>')
        pages.append('</section>')
    nav = '　'.join(f'<a href="#{escape(k)}">{escape(k)}</a>' for k in runs)
    head = """<!doctype html><meta charset=utf-8><title>PMX 逐帧对照</title>
<style>body{max-width:990px;margin:auto;font:16px/1.55 system-ui;background:#eff2f5;color:#152136}
nav,article{background:white;padding:14px;margin:10px 0}nav{position:sticky;top:0}
a{color:#09579a}div{display:flex;align-items:center}img{width:50%;height:330px;object-fit:contain}
section{scroll-margin-top:72px}p{margin:6px}h3{margin:0}</style>
<h1>PMX 逐帧对照</h1><p>左图为 MMD 9.32 原生渲染，右图为 Actors 离线人物卡。两侧独立取景，物理关闭。</p>
<p>0 静止　1 转头　2 左臂　3 右肘　4 眨眼　5 开口　6 混合表情　7 组合　8 回零</p>
<p>位移差按可见三角形角点统计。MMD 侧由导出矩阵和源权重重算。共同姿态使用源顶点及旋转中心。漫反射比较 RGBA 参数，不含游戏内光照。</p>"""
    (root/'index.html').write_text(head+'<nav>'+nav+'</nav>'+''.join(pages),encoding='utf8')
    (root/'summary.json').write_text(json.dumps(rows, indent=2),encoding='utf8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root',type=Path)
    parser.add_argument('runs',nargs='+')
    args = parser.parse_args()
    report(args.root,args.runs)
