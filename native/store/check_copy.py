"""Measure store listing drafts offline. This does not check a store account or build."""

import argparse
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parent
# Ordered like the plain-text blocks in STORE.md. Steam gives qualitative guidance.
FIELDS = (
    ("Steam short", None),
    ("Steam about", None),
    ("Apple subtitle", 30),
    ("Apple promo", 170),
    ("Apple description", 4000),
    ("Apple keywords", 100),
    ("Play short", 80),
    ("Play full", 4000),
)
DRAFT = re.compile(r"Draft for review|公開前の原稿|［[^］]+］|\[[^\]\n]+\](?!\()")


def check(folder, final_copy):
    def read(name):
        return (folder / name).read_text(encoding="utf-8")

    errors = []
    store = read("STORE.md")
    blocks = re.findall(r"^~~~text\n(.*?)\n~~~$", store, re.M | re.S)
    if len(blocks) != len(FIELDS):
        return [f"Expected {len(FIELDS)} listing fields, found {len(blocks)}"]

    title = "NEMESIS PACT"
    if title not in store or not 2 <= len(title) <= 30:
        errors.append("Check the shared game title")
    print(f"{folder.name} / title {len(title)} chars")
    for (name, limit), body in zip(FIELDS, blocks):
        byte_limit = name == "Apple keywords"
        size = len(body.encode("utf-8")) if byte_limit else len(body)
        print(f"  {name:<20} {size:>4} {'bytes' if byte_limit else 'chars'}")
        if not body.strip() or (limit and size > limit):
            errors.append(f"{name} is empty or exceeds its field limit")
        if name == "Steam short" and "\n" in body:
            errors.append("Keep the Steam short description on one line")
        if byte_limit and any(len(word.strip()) < 3 for word in body.split(",")):
            errors.append("Check short or empty Apple keywords")

    notes = len(read("REVIEW.md").encode("utf-8"))
    print(f"  Apple review notes   {notes:>4} bytes")
    if not 0 < notes <= 4000:
        errors.append("Review notes are empty or exceed 4000 bytes")
    if not read("QUICKSTART.md").strip():
        errors.append("Missing player guide")
    policy = read("PRIVACY.md")
    if not policy.strip() or DRAFT.search(policy):
        print("  Privacy policy draft still needs publisher review")
        if final_copy:
            errors.append("Unfinished privacy policy")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--final-copy", action="store_true", help="Flag draft privacy fields as errors")
    args = parser.parse_args()
    failed = False
    for locale in ("ja", "en"):
        try:
            errors = check(ROOT / locale, args.final_copy)
        except (OSError, UnicodeError) as exc:
            errors = [str(exc)]
        for error in errors:
            print(f"{locale} / {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
