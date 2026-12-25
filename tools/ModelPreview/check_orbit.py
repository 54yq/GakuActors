"""Run against a prepared local selection, without saving a card or showing a window."""
from pathlib import Path
import json
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops

sys.path.insert(0, str(Path(__file__).resolve().parent))
import orbit


def check(library, request):
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work) as temp:
        folder = Path(temp)
        orbit.prepare(library, request, folder)
        subprocess.run([orbit.HERE/'GakuActors.Preview.exe', folder, '--smoke'],
                       check=True, timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)

        def read(name):
            with Image.open(folder/(name+'.ppm')) as image:
                return image.convert('RGB')

        front = read('front')
        assert ImageChops.difference(front, read('turn')).getbbox(), 'unchanged after orbit'
        assert ImageChops.difference(front, read('head')).getbbox(), 'head view unavailable'
        assert not ImageChops.difference(front, read('reset')).getbbox(), 'reset changed frame'
        if 'native' in request:
            changed = ImageChops.difference(read('head'), read('bare')).getbbox()
            assert bool(changed) == bool(request['mask'] & 15), 'unexpected accessory visibility'


if __name__ == '__main__':
    for file in sys.argv[2:]:
        check(Path(sys.argv[1]), json.loads(Path(file).read_text('utf-8-sig')))
        print(Path(file).name, 'OK')
