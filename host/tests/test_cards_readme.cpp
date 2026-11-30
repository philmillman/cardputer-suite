#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "cards/readme_text.h"
#include "test.h"

using cards::readmeToText;

namespace {

std::string text(const std::string& markdown, int size = 8192) {
  std::vector<char> out(static_cast<size_t>(size) + 4, 'Z');
  readmeToText(markdown.c_str(), out.data(), size);
  for (int i = size; i < size + 4; ++i) CHECK(out[static_cast<size_t>(i)] == 'Z');
  const std::string s(out.data());
  for (char c : s) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n');
  return s;
}

}  // namespace

TEST(cards_readme_headings_and_paragraphs) {
  CHECK(text("# Compulidean\n\nDrum machine.\n\n## Use it ##\nTurn it on.") ==
        "# Compulidean\n\nDrum machine.\n\n# Use it\n\nTurn it on.");
  CHECK(text("Title\n=====\nSome words\nmore words\n\n\n\nEnd\n\n") ==
        "# Title\n\nSome words more words\n\nEnd");
  CHECK(text("Sub\n---\nx") == "# Sub\n\nx");
  CHECK(text("## The gate starts *closed* [here](x)") == "# The gate starts closed here");
  CHECK(text("#hashtag is not a heading") == "#hashtag is not a heading");
  CHECK(text("- item\n---\nafter") == "- item\n\nafter");  // a rule, not a heading
}

TEST(cards_readme_links_and_emphasis) {
  CHECK(text("A WIP port of my [Microlidian](https://github.com/doctea/Microlidian) project.") ==
        "A WIP port of my Microlidian project.");
  CHECK(text("**Dual oversampled wavefolder** with *two* _independent_ folders") ==
        "Dual oversampled wavefolder with two independent folders");
  CHECK(text("Use `audio_out_l` and cv_out_1, 2 * 3 = 6") == "Use audio_out_l and cv_out_1, 2 * 3 = 6");
  CHECK(text("See [the docs][1] and <https://example.org/x>.\n\n[1]: https://example.org/docs") ==
        "See the docs and https://example.org/x.");
  CHECK(text("Escaped \\*stars\\* and \\_under\\_") == "Escaped *stars* and _under_");
  CHECK(text("A [link (with parens)](https://x.org/a_(b)) here") == "A link (with parens) here");
  CHECK(text("~~gone~~ struck") == "gone struck");
}

TEST(cards_readme_rich_media_goes) {
  CHECK(text("Before\n\n![Panel](images/panel.png)\n\nAfter") == "Before\n\nAfter");
  CHECK(text("[![Build](https://img.shields.io/x.svg)](https://ci.example.org)\nText") == "Text");
  CHECK(text("Look: ![x](y.png) here") == "Look: here");
  CHECK(text("<img src=\"a.png\" width=\"200\">\nWords") == "Words");
  CHECK(text("<video controls>\n<source src=\"a.mp4\">\nCaption inside\n</video>\nAfter") ==
        "After");
  CHECK(text("<iframe src=\"https://www.youtube.com/embed/x\"></iframe>Kept") == "Kept");
  CHECK(text("<video src=\"a.mp4\" />Then") == "Then");
  CHECK(text("Text <!-- a note\nover lines --> more") == "Text more");
  CHECK(text("Text <!-- one line --> more") == "Text more");
  CHECK(text("https://www.youtube.com/watch?v=abc\n\nhttps://youtu.be/abc\n\nhttps://example.org") ==
        "https://example.org");
  CHECK(text("<p align=\"center\"><b>Bold</b> words<br>next</p>") == "Bold words next");
  CHECK(text("<picture><source srcset=\"a.webp\"><img src=\"a.png\"></picture>\nKept") == "Kept");
}

TEST(cards_readme_tables) {
  const std::string table =
      "## Panel / I/O\n\n"
      "Left column of jacks = **channel 1**.\n\n"
      "| Control | Function |\n"
      "| --- | --- |\n"
      "| **Audio In 1 / 2** | Channel input \xe2\x80\x94 the signal to fold. |\n"
      "| **Knob X** | Channel 1 fold drive (depth). Low \xe2\x89\x88 clean. |\n"
      "| Switch | Down = triangle | Up = clip |\n"
      "|  | Only text |\n"
      "\nAfter";
  CHECK(text(table) ==
        "# Panel / I/O\n\nLeft column of jacks = channel 1.\n\n"
        "Audio In 1 / 2: Channel input - the signal to fold.\n"
        "Knob X: Channel 1 fold drive (depth). Low ~ clean.\n"
        "Switch: Down = triangle - Up = clip\n"
        "Only text\n\nAfter");
  // A table without a header row keeps every row.
  CHECK(text("| a | b |\n| c | d |") == "a: b\nc: d");
}

TEST(cards_readme_lists_quotes_and_code) {
  CHECK(text("- one\n* two\n+ three\n1. first\n12) twelfth") ==
        "- one\n- two\n- three\n1. first\n12. twelfth");
  CHECK(text("> Status: **0.1** \xe2\x80\x94 tested\n> > nested") ==
        "Status: 0.1 - tested nested");
  CHECK(text("Run:\n\n```bash\n# not a heading\nmake  all\n```\n\nDone") ==
        "Run:\n\n  # not a heading\n  make all\n\nDone");
  CHECK(text("~~~\n![kept](as text)\n~~~") == "  ![kept](as text)");
  CHECK(text("***\n___\n- - -\nx") == "x");
}

TEST(cards_readme_full_and_edges) {
  CHECK(text("") == "");
  CHECK(text("\n\n  \n") == "");
  CHECK(text("Caf\xc3\xa9 \xe2\x80\x9cquoted\xe2\x80\x9d") == "Cafe \"quoted\"");
  CHECK(text("A\r\nB\r\n") == "A B");
  // A list item's lines are joined, and so is a paragraph's, but not one to the other.
  CHECK(text("- one\n  more\n- two\n\nPara\nmore") == "- one more\n- two\n\nPara more");
  CHECK(text("> Tip:\n>\n> ```sh\n> # comment\n> make\n> ```\nAfter") ==
        "Tip:\n\n  # comment\n  make\n\nAfter");
  // Whole lines, or nothing.
  CHECK(text("first line\n\nsecond line\n\nthird", 26) == "first line\n\nsecond line");
  CHECK(text("abcdef", 4) == "");
  char one[1] = {'Z'};
  readmeToText("x", one, 1);
  CHECK(one[0] == '\0');
  readmeToText(nullptr, one, 1);
  CHECK(one[0] == '\0');
  // A line longer than the converter reads is cut, not lost.
  const std::string longLine(5000, 'a');
  CHECK(text(longLine).size() > 500);
  // An unclosed element drops the rest, and nothing breaks.
  CHECK(text("Before\n<video>\nnever closed\n") == "Before");
}
