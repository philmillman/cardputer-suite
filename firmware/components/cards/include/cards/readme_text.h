#pragma once

namespace cards {

// A card's README.md as text the screen can show: Markdown taken down to plain ASCII
// lines, with the pictures, videos and HTML left out.
//
//   # Heading          a heading, any level, starts with "# " and nothing else does
//   - item             a list item; a numbered one keeps its number
//   Knob X: Drive      a table row, its first cell before the rest
//     code             a code block, two spaces in
//
// Links keep their words and lose their address. Bold, italics and code marks go. A
// table's header row and the line under it go, and so do pictures, HTML comments,
// <video>, <iframe>, <audio>, <picture>, <object> and <svg> with all inside them, a line
// that's only the address of a video, and a link's address kept elsewhere ([1]: https...).
// Runs of blank lines become one. Lines are joined with '\n' and aren't wrapped.
//
// Writes at most `size` - 1 characters to `out` and terminates it, stopping at the end of
// a whole line when it's full.
void readmeToText(const char* markdown, char* out, int size);

}  // namespace cards
