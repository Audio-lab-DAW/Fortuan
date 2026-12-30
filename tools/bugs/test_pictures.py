import pathlib
import tempfile

import numpy as np
from PIL import Image

import pictures


def main():
    with tempfile.TemporaryDirectory() as t:
        t = pathlib.Path(t)
        for d in "abc":
            (t / d).mkdir()
        rng = np.random.default_rng(1)
        for i in range(4):
            im = rng.integers(0, 255, (300, 400, 3), np.uint8)
            Image.fromarray(im).save(t / "a" / f"{i}.png")
            n = im.copy()
            if i < 2:  # the same button changed its colour in two windows
                im[100:120, 200:260] = 10
                Image.fromarray(im).save(t / "a" / f"{i}.png")
                n = im.copy()
                n[100:120, 200:260] = 90
            if i == 3:
                n[5, 5] ^= 1  # one pixel, one step
            m = n.copy()
            n[250:260, 10:20] = 1  # moves by itself
            m[250:260, 10:20] = 2
            Image.fromarray(n).save(t / "b" / f"{i}.png")
            Image.fromarray(m).save(t / "c" / f"{i}.png")
        Image.fromarray(im).save(t / "b" / "extra.png")
        r = pictures.compare(t / "a", t / "b", pictures.moving(t / "b", t / "c", {}))
        assert [c["in"] for c in r["changes"]] == [["0.png", "1.png"], ["3.png"]], r
        assert r["same"] == 1 and r["new"] == ["extra.png"] and not r["gone"], r
        pictures.sheets(t / "a", t / "b", r, t / "out")
        assert (t / "out" / "sheet-1.png").exists()
    print("ok   the same change counts once, one pixel is seen, what moves by itself is left out")


main()
