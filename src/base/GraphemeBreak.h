#pragma once

namespace ui {
namespace GraphemeBreak {

// Whether `c` always joins the code point before it into one grapheme cluster (Grapheme_Cluster_Break Extend, ZWJ
// or SpacingMark: combining marks, variation selectors, emoji modifiers and tags, joiners).
bool JoinsPrevious(char32_t c);

} // namespace GraphemeBreak
} // namespace ui
