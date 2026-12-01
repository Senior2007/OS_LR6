"""Build the diagrams and charts for the report. Requires Pillow."""
import argparse
import csv
import math
from pathlib import Path
from statistics import mean

from PIL import Image, ImageDraw, ImageFont

INK = "#26313c"
BLUE = "#255783"
RUST = "#a7492e"
GRID = "#dbe0e6"
WHITE = "#ffffff"


def font(size, bold=False):
    names = (
        ("Arial Bold.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf")
        if bold else ("Arial.ttf", "arial.ttf", "DejaVuSans.ttf")
    )
    locations = ("", "/System/Library/Fonts/Supplemental", "C:/Windows/Fonts")
    for folder in locations:
        for name in names:
            try:
                return ImageFont.truetype(str(Path(folder) / name), size)
            except OSError:
                continue
    raise OSError("Install Arial or DejaVu Sans to render Cyrillic labels")


def label(draw, point, text, size=28, fill=INK, bold=False, anchor="mm"):
    draw.text(point, text, font=font(size, bold), fill=fill, anchor=anchor)


def arrow(draw, start, end, color=INK):
    draw.line((start, end), fill=color, width=3)
    angle = math.atan2(end[1] - start[1], end[0] - start[0])
    tips = [(end[0] - 13 * math.cos(angle + side * 0.53),
             end[1] - 13 * math.sin(angle + side * 0.53)) for side in (-1, 1)]
    draw.polygon([end, *tips], fill=color)


def tree_diagram(target):
    img = Image.new("RGB", (1320, 320), WHITE)
    draw = ImageDraw.Draw(img)
    levels = [(85, "Run_<RUN_ID>", "Base, Drop, Item_*", BLUE),
              (230, "GroupA", "Item_* (индивидуальный набор)", RUST),
              (375, "Level2", "Base, Drop, Item_*", RUST)]
    for index, (x, key, values, color) in enumerate(levels):
        y = 55 + index * 100
        if index:
            px = levels[index - 1][0]
            draw.line((px + 22, y - 70, px + 22, y, x, y), fill=GRID, width=4)
        draw.rounded_rectangle((x, y - 30, x + 250, y + 30), radius=9,
                               fill=WHITE, outline=color, width=3)
        label(draw, (x + 125, y), key, 29, color, True)
        label(draw, (x + 285, y), values, 28, anchor="lm")
    img.save(target)


def sequence_diagram(target):
    img = Image.new("RGB", (1320, 510), WHITE)
    draw = ImageDraw.Draw(img)
    actors = [(175, "writer.exe"), (660, "Реестр / событие"), (1145, "monitor.exe")]
    for x, name in actors:
        draw.rounded_rectangle((x - 153, 12, x + 153, 73), radius=8, outline=INK, width=2)
        label(draw, (x, 43), name, 29, bold=True)
        for y in range(83, 498, 16):
            draw.line((x, y, x, y + 9), fill=GRID, width=3)
    messages = [
        (122, 1145, 660, "Подписка и начальный снимок"),
        (199, 175, 660, "Запись значения"),
        (276, 660, 1145, "Сигнал события"),
        (353, 1145, 660, "Повторная подписка"),
        (430, 1145, 660, "Чтение нового снимка"),
    ]
    for y, start, end, text in messages:
        label(draw, ((start + end) / 2, y - 19), text, 26)
        arrow(draw, (start, y), (end, y), BLUE)
    label(draw, (1144, 478), "Сравнение снимков", 25, BLUE, True)
    img.save(target)


def graph(rows, metric, target):
    timing = metric == "snapshot_ms"
    img = Image.new("RGB", (1480, 640), WHITE)
    draw = ImageDraw.Draw(img)
    title = ("Время снятия и сравнения итогового снимка" if timing
             else "Различия между начальным и итоговым состояниями")
    label(draw, (740, 35), title, 36, bold=True)
    label(draw, (25, 82), "Время, мс" if timing else "Итоговые различия, шт.", 25, anchor="lm")
    counts = sorted({int(row["count"]) for row in rows})
    maximum = max(float(row[metric]) for row in rows)
    unit = 10.0 ** math.floor(math.log10(maximum / 5)) if maximum else 1.0
    step = next(n * unit for n in (1, 2, 2.5, 5, 10) if n * unit >= maximum / 5)
    limit = max(step, math.ceil(maximum / step) * step)
    top, bottom = 164, 490
    modes = [("key", "Только раздел", BLUE), ("tree", "Всё дерево", RUST)]
    profiles = [("standard", "Стандартный набор"), ("individual", "Индивидуальный набор")]
    for pane, (profile, caption) in enumerate(profiles):
        left = 120 + 710 * pane
        right = left + 575
        label(draw, ((left + right) / 2, 115), caption, 29, bold=True)
        y_at = lambda value: bottom - (bottom - top) * value / limit
        for tick in range(round(limit / step) + 1):
            value = tick * step
            y = y_at(value)
            draw.line((left, y, right, y), fill=GRID, width=2)
            label(draw, (left - 15, y), f"{value:g}".replace(".", ","), 25, anchor="rm")
        draw.line((left, top, left, bottom, right, bottom), fill=INK, width=3)
        first, last = counts[0], counts[-1]
        xs = {n: left + 43 + (right - left - 86) * (n - first) / max(1, last - first)
              for n in counts}
        for n, x in xs.items():
            label(draw, (x, bottom + 32), str(n), 25)
        for mode, _, color in modes:
            points = []
            for n, x in xs.items():
                values = [float(r[metric]) for r in rows if r["profile"] == profile
                          and r["mode"] == mode and int(r["count"]) == n]
                if not values:
                    continue
                points.append((x, y_at(mean(values))))
                if timing:
                    high, low = y_at(max(values)), y_at(min(values))
                    draw.line((x, high, x, low), fill=color, width=2)
                    for y in (high, low):
                        draw.line((x - 8, y, x + 8, y), fill=color, width=2)
            if len(points) > 1:
                draw.line(points, fill=color, width=5)
            for x, y in points:
                draw.ellipse((x - 7, y - 7, x + 7, y + 7), fill=color)
    label(draw, (740, 557), "Число записей, шт.", 28)
    for x, (_, name, color) in zip((445, 824), modes):
        draw.line((x, 609, x + 55, 609), fill=color, width=5)
        label(draw, (x + 67, 608), name, 25, anchor="lm")
    img.save(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv_file", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with args.csv_file.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    tree_diagram(args.output / "tree.png")
    sequence_diagram(args.output / "sequence.png")
    graph(rows, "snapshot_ms", args.output / "timing.png")
    graph(rows, "total", args.output / "differences.png")


if __name__ == "__main__":
    main()
