#pragma once
// Minimal dependency-free PDF 1.4 writer (text only, standard fonts, no compression) for examination reports.
#include <string>
#include <vector>

namespace rx {

class PdfDocument {
 public:
  PdfDocument(std::string title, std::string footerText);
  void heading(const std::string& text, int level = 1);
  void paragraph(const std::string& text);
  void mono(const std::string& text);                        // preformatted, hard-wrapped
  void keyValue(const std::string& key, const std::string& value, const std::string& basis = {});
  // widths are in characters; cells are truncated with an ellipsis to fit
  void table(const std::vector<std::string>& header, const std::vector<std::vector<std::string>>& rows, const std::vector<int>& widths);
  void spacer(int lines = 1);
  void pageBreak();
  int pageCount() const;
  std::string finish() const;                                // complete PDF file bytes

  // exposed for tests
  static std::string sanitize(const std::string& utf8);      // non-ASCII -> '?', control chars removed
  static std::string escape(const std::string& s);           // PDF string escaping

 private:
  struct Line { int font; double size; std::string text; double indent; };
  struct Page { std::vector<Line> lines; double y = 0; };
  void ensure(double needed);
  void add(int font, double size, const std::string& text, double indent = 0);
  void wrap(int font, double size, const std::string& text, double indent, double firstIndent = -1);
  std::string title_, footer_;
  std::vector<Page> pages_;
};

}  // namespace rx
