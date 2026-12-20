# Unicode Character Database (excerpts)

What pp-cpp-ui needs from the Unicode Character Database, version 18.0.0, to find extended grapheme cluster boundaries
(Unicode Standard Annex #29) in `src/base/GraphemeBreak.cpp`. Licence: `LICENSE` (Unicode License v3).

- `grapheme_break_table.h` is generated, not edited: each code point's `Grapheme_Cluster_Break`,
  `Indic_Conjunct_Break` and `Extended_Pictographic`, as sorted ranges.
- `GraphemeBreakTest.txt` is the database's conformance test, unchanged; `src/base/tests/GraphemeBreak_test.cpp` runs
  every line of it.

## Moving to a new Unicode version

Fetch the version's files into an empty folder, regenerate the table, and replace the test file:

```sh
v=18.0.0; d=/tmp/ucd-$v; mkdir -p "$d"
for f in auxiliary/GraphemeBreakProperty.txt auxiliary/GraphemeBreakTest.txt emoji/emoji-data.txt \
         DerivedCoreProperties.txt; do
  curl -fsS -o "$d/$(basename $f)" "https://www.unicode.org/Public/$v/ucd/$f"
done
python3 -I scripts/gen_grapheme_break_table.py "$d"
cp "$d/GraphemeBreakTest.txt" third_party/unicode/
```

Then read the version's UAX #29 for changed rules (the conformance test fails on them; Unicode 18 changed GB9c),
update the version in `third_party/UPSTREAM.json`, `THIRD_PARTY_NOTICES.md` and this file, and the licence if it
changed.
