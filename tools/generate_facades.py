"""Запускать Python из окружения MatFuse; путь к MatFuse — первый аргумент."""
import os
import sys
from pathlib import Path
import numpy as np

PROMPTS = {
    'panel_aggregate': 'light grey-beige exposed aggregate concrete wall panel, subtle weathering',
    'brick_silicate': 'weathered white-grey silicate brick wall, mortar joints, realistic urban facade',
    'brick_ochre': 'ochre yellow clay brick wall facade, subtle color variation, clean mortar',
    'plaster_worn': 'painted rough exterior stucco plaster wall, subtle micro-cracks and dust',
    'plinth_concrete': 'weathered dark grey architectural concrete plinth, fine pores and water stains',
}

if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve()
    out = Path(os.environ['TEMP']) / 'opencode'
    os.chdir(root)
    sys.path[:0] = ['src', 'vendor/taming-transformers']
    sys.argv[1:] = ['--ckpt', 'checkpoints/matfuse-full.ckpt',
                    '--config', 'src/configs/diffusion/matfuse-ldm-vq_f8.yaml']
    from utils import inference_helpers as mf

    for i, (name, prompt) in enumerate(PROMPTS.items()):
        target = out / (name + '.npy')
        if target.exists():
            continue
        sketch = None
        if name.startswith('brick'):
            y, x = np.indices((512, 512))
            sketch = (((y % 32 < 2) | ((x + 64*(y//32)) % 128 < 2))*255).astype('uint8')
        maps = mf.run_generation(None, None, sketch, prompt + ', seamless PBR texture',
                                 1, 512, 40, 431+i, 0., 5.)[2:]
        print(name, np.shape(maps), flush=True)
        np.save(target, maps)
