#!/usr/bin/env python3
"""Drop the nations that the port never uses from a copy of Freeciv's data.

Usage: trim_nations.py <data folder>

The menu and the AI only take nations of the "Core" set, but Freeciv reads all
573 files for each game. On the console that was 3 of the 10 seconds of a start.
Changes the folder in place. A second run changes nothing. Never run it on
freeciv/data itself: scripts/extract_nations.py reads that.
"""

import os
import re
import sys

INCLUDE = re.compile(r'^\*include "(nation/[^"]+)"')
CORE = re.compile(r'^groups\s*=[^\n]*"Core"', re.M)


def main():
    data = sys.argv[1]
    path = os.path.join(data, 'default', 'nationlist.ruleset')
    with open(path, encoding='utf-8') as f:
        lines = f.readlines()
    kept, dropped = [], []
    for line in lines:
        found = INCLUDE.match(line)
        if found:
            nation = os.path.join(data, found.group(1))
            with open(nation, encoding='utf-8') as f:
                if not CORE.search(f.read()):
                    dropped.append(nation)
                    continue
        kept.append(line)
    left = sum(1 for line in kept if INCLUDE.match(line))
    if left < 40:
        sys.exit(f'only {left} core nations in {path}, so the format has changed')
    # The list first: a stop in between must not leave names without a file.
    with open(path, 'w', encoding='utf-8') as f:
        f.writelines(kept)
    for nation in dropped:
        os.remove(nation)
    print(f'{left} nations kept, {len(dropped)} dropped')


main()
