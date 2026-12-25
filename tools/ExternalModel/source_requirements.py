"""Validate downloader jobs before modifying the library or looking up cached cards."""
def require_source(job, game):
    directory = 'source-unity' if game in ('CGSS', 'UMA') else 'source'
    folder = job / directory
    missing = []
    if directory == 'source-unity' and not (job / 'parts.json').is_file():
        missing.append('parts.json')
    if not folder.is_dir() or not any(p.is_file() and p.stat().st_size for p in folder.iterdir()):
        missing.append(directory)
    if missing:
        raise ValueError('请用新版下载器重新导出完整模型，缺少 ' + '、'.join(missing))
