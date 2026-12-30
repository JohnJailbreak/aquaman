#!/usr/bin/env python3
"""Generate the user-facing setting reference from the same rows as the pane."""
import argparse
import csv
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
README = ROOT / 'README.md'
START = '<!-- settings:start -->'
END = '<!-- settings:end -->'
UNITS = {
    'minMajor': 'HID radius', 'maxMajor': 'HID radius', 'minMinor': 'HID radius',
    'maxMinor': 'HID radius', 'minRatio': 'ratio', 'minQuality': 'HID quality',
    'minDensity': 'HID density', 'maxIrregularity': 'HID irregularity', 'jitter': 'widths',
    'radiusJitter': 'HID radius', 'spotWidth': 'widths', 'flowMin': 'widths/s',
    'flowMax': 'widths/s', 'flowCos': 'cosine', 'flowStraight': 'ratio',
    'flowCV': 'ratio', 'flowSamples': 'intervals', 'gravityMin': 'g',
    'sprayCount': 'contacts', 'swipeWidth': 'widths'
}


def table():
    group = None
    result = []
    for line in (ROOT / 'Core/Settings.def').read_text().splitlines():
        if not line.startswith('AQ_SETTING('):
            continue
        key, kind, section, label, default, low, high, detail = next(
            csv.reader([line[len('AQ_SETTING('):-1]], skipinitialspace=True))
        if section != group:
            group = section
            result += ['', f'### {group}', '', '| Setting | Default | Unit | Allowed | Effect |',
                       '|---|---:|---|---|---|']
        bounds = f'{low}–{high}'
        if kind == 'Toggle':
            default, unit, bounds = ('Off', 'On')[int(default)], 'switch', 'Off / On'
        elif kind == 'Choice':
            default, unit = ('Disabled', 'Up then Down', 'Down then Up')[int(default)], 'order'
        elif key.endswith('Ms'):
            unit = 'ms'
        elif section == 'Scoring' and key not in UNITS:
            unit = 'points'
        else:
            unit = UNITS[key]
        label = label.removesuffix(' (ms)').removesuffix(' (g)')
        result.append(f'| {label} | {default} | {unit} | {bounds} | {detail} |')
    return '\n'.join(result) + '\n\n'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    old = README.read_text()
    before, end = old.split(START)
    _, after = end.split(END)
    new = before + START + '\n' + table() + END + after
    if args.write:
        README.write_text(new)
    elif old != new:
        raise SystemExit('Run python3 tools/settings_docs.py --write to refresh README.md')
    print('README matches Core/Settings.def')


if __name__ == '__main__':
    main()
