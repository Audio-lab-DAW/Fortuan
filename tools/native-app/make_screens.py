#!/usr/bin/env python3
"""Makes the list of screens Fortuan knows (native/app/res/screens) from the linuxhw/EDID collection (CC BY 4.0).

  git clone --depth 1 https://github.com/linuxhw/EDID <dir>
  python3 -I tools/native-app/make_screens.py <dir>

oled.txt   one line a screen: code, dots (T triangle, W with a white dot, D diamond, S stripes), name
lcd.bin    every other code, 4 bytes each, sorted: maker (as in the EDID) and model. Ordinary LCD screens: stripes
Codes that stand for several kinds of screen (a TV maker's one name for all) are left out: Fortuan asks then."""
import pathlib, re, struct, sys

src, out = pathlib.Path(sys.argv[1]), pathlib.Path(__file__).resolve().parents[2] / "native/app/res/screens"
ROW = re.compile(r"\| (.+?)\s*\| ([A-Z]{3}[0-9A-F]{4})\s*\| (.*?)\s*\| (\S*)\s*\| *([\d.]*)\s*\| (\d*)\s*\| \[\w+\]\(<(.+?)>\)")
XY = [re.compile(k + r"\s*: ([\d.]+), ([\d.]+)") for k in ("Red", "Green", "Blue")]
# QD-OLED by what it says of its colours. LCD screens with quantum dots can say the same: those are named here
NOT_QD = re.compile(r"^(AUO|BOE|HEC|LHC|MSI3CC2|MSI5CC2|PHLC179|AOCB905|SAM7859)")
WOLED = re.compile(r"PG27AQDM|XG27AQDMG|PG27AQWP|XG27AQWMG|PG32UCDP|XG32UCWMG|PG34WCDM|PG39WCDM|PG42UQ|PG48UQ|AG276QZD$|\bX27U|FO48U|45WQHD240|27QHD240|AW5520|OLED\d\d-H1|"
                   r"2[7]GR95|27GS95|32GS95|34GS95|39GS95|45GR95|45GS95|45GX9|48GQ900|42M2N8900|OMEN 27k OLED|MO27Q28")
WOLED_CODES = set("GSM5C33 GSM5C34 GSM5C7C GSM5C7D GSM5CA7 GSM77BC GSM77BD GSM780B GSM780C GSM780D GSM780E GSM780F GSM7846 GSM9E83 GSM9E84 GSM9E8B GSM9E8C GSM9E9A GSM9E9B GSM9E9D".split())
MIXED = re.compile(r"OLED|LG TV|LG SMART|^SAMSUNG$|SMART ?TV|^S9\dD|^S9[05][BCF]|^QN\d|SONY TV|TV\b|AV Receiver|FTV|HISENSE|Beyond TV|ULTRAGEAR\+", re.I)
PHONEISH = re.compile(r"^(ATNA|AMS|SDC)")
oled, lcd, mixed = {}, set(), set()
for line in open(src / "DigitalDisplay.md", encoding="utf-8", errors="replace"):
    m = ROW.match(line)
    if not m:
        continue
    maker, code, name, _res, inch, _year, path = m.groups()
    try:
        text = (src / path).read_text(errors="replace")
    except OSError:
        text = ""
    q = [r.search(text) for r in XY]
    c = [float(v) for g in q for v in g.groups()] if all(q) else None
    qd = c and c[0] >= .682 and c[1] <= .308 and .22 <= c[2] <= .252 and c[3] >= .705
    if qd and not NOT_QD.match(code) and code != "GSM5CDB":
        oled[code] = ("T", name)
    elif WOLED.search(name) or code in WOLED_CODES:
        oled.setdefault(code, ("W", name))
    elif PHONEISH.match(name) or (code.startswith("SDC") and inch and float(inch) < 19):
        oled.setdefault(code, ("D", name or "Laptop OLED"))
    elif MIXED.search(name) or qd or "Organic LED" in text or not name and code.startswith("LGD07"):
        mixed.add(code)
    else:
        lcd.add(code)
lcd -= set(oled) | mixed
word = lambda k: ((ord(k[0]) - 64) << 10 | (ord(k[1]) - 64) << 5 | (ord(k[2]) - 64)) << 16 | int(k[3:], 16)
out.mkdir(exist_ok=True)
(out / "lcd.bin").write_bytes(b"".join(struct.pack("<I", w) for w in sorted(map(word, lcd))))
(out / "oled.txt").write_text("".join(f"{k} {d} {n}\n" for k, (d, n) in sorted(oled.items())))
print(len(lcd), "LCD,", len(oled), "OLED,", len(mixed), "left out")
