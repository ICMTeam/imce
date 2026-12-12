# SPDX-License-Identifier: Apache-2.0
"""Check of CTX-DEPS A1: ADR 0003 and docs/dependencies.json agree.

    python3 -I check_manifest.py [--mutants] <ADR 0003> <dependencies.json>

The table of the ADR's "## Decision" section, with the columns Library,
Version, Licence, Consumer and Alternatives compared, must list exactly the
libraries of the manifest's "engine" list, with the same version, licence
and consumer; every row names its alternatives, and each alternative is
discussed in the "## Options" section. Every manifest entry has a name,
version, licence, consumer, use, https URL naming its version and a SHA-256.

With --mutants the check is run on altered copies, each of which must be
refused with its own diagnostic, and on an unaltered copy, which must pass.
Exit status 0 when everything holds, 1 otherwise.
"""

import copy
import json
import re
import sys

COLUMNS = ["library", "version", "licence", "consumer", "alternatives compared"]
FIELDS = ["name", "version", "licence", "consumer", "use", "url", "sha256"]


def sections(text):
    """Maps each level-2 heading of a Markdown text to its body lines.

    Lines inside fenced code blocks are never headings.
    """
    result = {}
    current = None
    fence = None
    for line in text.splitlines():
        stripped = line.strip()
        marker = re.match(r"^(`{3,}|~{3,})", stripped)
        if marker:
            if fence is None:
                fence = marker.group(1)[0]
            elif stripped[0] == fence:
                fence = None
        if fence is None and re.match(r"^## ", line):
            current = line[3:].strip()
            result.setdefault(current, [])
            result[current].append(None)  # marks each occurrence
            continue
        if current is not None:
            result[current].append(line)
    return result


def section(found, prefix, problems):
    """Body of the one section whose heading starts with prefix."""
    names = [name for name in found if name.split(" (")[0] == prefix]
    count = sum(found[name].count(None) for name in names)
    if count != 1:
        problems.append(f'ADR: {count} "## {prefix}" sections, expected 1')
        return []
    return [line for line in found[names[0]] if line is not None]


def cells(line):
    return [cell.strip().strip("`").strip() for cell in line.strip()[1:-1].split("|")]


def table(lines, problems):
    """The rows of the first table in lines, as dicts keyed by column."""
    rows = [line for line in lines if line.strip().startswith("|")]
    if len(rows) < 2:
        problems.append("ADR: the Decision section has no table")
        return []
    header = [cell.lower() for cell in cells(rows[0])]
    if header != COLUMNS:
        problems.append(f"ADR: the Decision table's columns are {header}, expected {COLUMNS}")
        return []
    result = []
    for line in rows[2:]:
        values = cells(line)
        if len(values) != len(COLUMNS):
            problems.append(f"ADR: malformed table row: {line.strip()}")
            continue
        result.append(dict(zip(COLUMNS, values)))
    return result


def check(adr_text, manifest):
    """Returns the list of problems; empty when A1 holds."""
    problems = []
    found = sections(adr_text)
    rows = table(section(found, "Decision", problems), problems)
    # Emphasis and code marks are ignored when looking for an alternative.
    options = re.sub(r"[*`]", "", "\n".join(section(found, "Options", problems)))

    entries = manifest.get("engine")
    if not isinstance(entries, list):
        return problems + ['manifest: no "engine" list']
    by_name = {}
    for entry in entries:
        if not isinstance(entry, dict):
            problems.append(f"manifest: entry is not an object: {entry!r}")
            continue
        missing = [f for f in FIELDS if not isinstance(entry.get(f), str) or not entry[f]]
        if missing:
            problems.append(f"manifest: {entry.get('name')!r} lacks {', '.join(missing)}")
            continue
        name = entry["name"]
        if name in by_name:
            problems.append(f"manifest: {name} is listed twice")
        by_name[name] = entry
        if not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]):
            problems.append(f"manifest: the sha256 of {name} is not 64 lower-case hex digits")
        if not entry["url"].startswith("https://") or entry["version"] not in entry["url"]:
            problems.append(f"manifest: the url of {name} is not https or does not name {entry['version']}")

    listed = {}
    for row in rows:
        name = row["library"]
        if name in listed:
            problems.append(f"ADR: {name} is listed twice")
        listed[name] = row
        entry = by_name.get(name)
        if entry is None:
            problems.append(f"ADR: {name} is not in the manifest")
            continue
        for column in ("version", "licence", "consumer"):
            if row[column] != entry[column]:
                problems.append(
                    f"ADR: the {column} of {name} is {row[column]!r}, the manifest has {entry[column]!r}"
                )
        alternatives = [a.strip() for a in row["alternatives compared"].split(",") if a.strip()]
        if not alternatives:
            problems.append(f"ADR: no alternatives compared for {name}")
        for alternative in alternatives:
            key = alternative.split(" (")[0]
            if key not in options:
                problems.append(f"ADR: the alternative {key!r} of {name} is not discussed in Options")
    for name in by_name:
        if name not in listed:
            problems.append(f"ADR: {name} of the manifest is not in the Decision table")
    return problems


def mutants(adr_text, manifest):
    """(description, ADR text, manifest, expected diagnostic) per mutant."""
    first = manifest["engine"][0]
    name = first["name"]
    row = next(l for l in adr_text.splitlines() if l.startswith(f"| {name} |") or l.startswith(f"| `{name}` |"))

    def edit_manifest(change):
        changed = copy.deepcopy(manifest)
        change(changed["engine"])
        return changed

    def replace_cell(index, value):
        parts = row.split("|")
        parts[index + 1] = f" {value} "
        return adr_text.replace(row, "|".join(parts))

    return [
        ("row removed", adr_text.replace(row + "\n", ""), manifest,
         f"{name} of the manifest is not in the Decision table"),
        ("version differs", replace_cell(1, "0.0.1"), manifest, f"the version of {name}"),
        ("consumer differs", replace_cell(3, "nobody"), manifest, f"the consumer of {name}"),
        ("no alternatives", replace_cell(4, ""), manifest, f"no alternatives compared for {name}"),
        ("alternative not discussed", replace_cell(4, "Nonexistent Library 9"), manifest,
         "'Nonexistent Library 9'"),
        ("extra row", adr_text.replace(row, row + "\n" + row.replace(name, "Extra"), 1), manifest,
         "Extra is not in the manifest"),
        ("second Decision section", adr_text + "\n## Decision\n", manifest, '2 "## Decision" sections'),
        ("licence differs", adr_text,
         edit_manifest(lambda e: e[0].update(licence="GPL-3.0-only")), f"the licence of {name}"),
        ("entry duplicated", adr_text,
         edit_manifest(lambda e: e.append(copy.deepcopy(e[0]))), f"{name} is listed twice"),
        ("sha256 missing", adr_text, edit_manifest(lambda e: e[0].pop("sha256")), "lacks sha256"),
        ("sha256 malformed", adr_text,
         edit_manifest(lambda e: e[0].update(sha256=e[0]["sha256"].upper())), "64 lower-case hex"),
        ("url without version", adr_text,
         edit_manifest(lambda e: e[0].update(url="https://example.org/latest.tar.gz")),
         "does not name"),
        ("entry removed", adr_text, edit_manifest(lambda e: e.pop(0)), f"{name} is not in the manifest"),
    ]


def main(argv):
    run_mutants = "--mutants" in argv
    paths = [a for a in argv if a != "--mutants"]
    if len(paths) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    with open(paths[0], encoding="utf-8") as stream:
        adr_text = stream.read()
    with open(paths[1], encoding="utf-8") as stream:
        manifest = json.load(stream)

    if not run_mutants:
        problems = check(adr_text, manifest)
        for problem in problems:
            print(problem)
        if problems:
            return 1
        print(f"ADR 0003 and the manifest agree on {len(manifest['engine'])} libraries")
        return 0

    failures = 0
    if check(adr_text, manifest):
        print("FAIL unaltered copy is refused")
        failures += 1
    else:
        print("PASS unaltered copy is accepted")
    for description, text, changed, expected in mutants(adr_text, manifest):
        problems = check(text, changed)
        if any(expected in problem for problem in problems):
            print(f"PASS {description}: refused ({expected})")
        else:
            print(f"FAIL {description}: expected {expected!r}, got {problems}")
            failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
