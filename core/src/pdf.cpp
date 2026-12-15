#include "recoverx/pdf.hpp"
#include "recoverx/common.hpp"
#include <algorithm>
#include <cstdio>

namespace rx {
namespace {
constexpr double kW = 595.0, kH = 842.0, kMargin = 50.0, kTop = 60.0, kBottom = 60.0;
constexpr int kHelv = 1, kCourier = 2, kBold = 3;
double charW(int font, double size) { return size * (font == kCourier ? 0.6 : 0.55); }
}  // namespace

std::string PdfDocument::sanitize(const std::string& in) {
  std::string out;
  for (std::size_t i = 0; i < in.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(in[i]);
    if (c == '\t') out += "    ";
    else if (c < 32 || c == 127) continue;
    else if (c < 127) out += static_cast<char>(c);
    else if ((c & 0xC0) != 0x80) out += '?';     // one '?' per UTF-8 code point
  }
  return out;
}
std::string PdfDocument::escape(const std::string& s) {
  std::string o;
  for (char c : s) { if (c == '(' || c == ')' || c == '\\') o += '\\'; o += c; }
  return o;
}

PdfDocument::PdfDocument(std::string title, std::string footer) : title_(sanitize(title)), footer_(sanitize(footer)) { pages_.push_back({{}, kTop}); }

void PdfDocument::ensure(double needed) {
  if (pages_.back().y + needed > kH - kBottom) pages_.push_back({{}, kTop});
}
void PdfDocument::add(int font, double size, const std::string& text, double indent) {
  double lh = size * 1.3;
  ensure(lh);
  auto& p = pages_.back();
  p.y += lh;
  p.lines.push_back({font, size, text, indent});
}
void PdfDocument::wrap(int font, double size, const std::string& raw, double indent, double firstIndent) {
  auto text = sanitize(raw);
  double width = kW - 2 * kMargin - indent;
  std::size_t maxChars = std::max<std::size_t>(10, static_cast<std::size_t>(width / charW(font, size)));
  bool first = true;
  std::size_t pos = 0;
  if (text.empty()) { add(font, size, "", indent); return; }
  while (pos < text.size()) {
    std::size_t len = std::min(maxChars, text.size() - pos);
    if (pos + len < text.size() && font != kCourier) {          // break at a space where possible
      auto sp = text.rfind(' ', pos + len);
      if (sp != std::string::npos && sp > pos + len / 3) len = sp - pos;
    }
    std::string seg = text.substr(pos, len);
    while (!seg.empty() && seg.front() == ' ' && !first) seg.erase(seg.begin());
    add(font, size, seg, first && firstIndent >= 0 ? firstIndent : indent);
    pos += len;
    while (pos < text.size() && text[pos] == ' ') ++pos;
    first = false;
  }
}

void PdfDocument::heading(const std::string& text, int level) {
  spacer(1);
  double size = level == 1 ? 15 : level == 2 ? 12.5 : 11;
  ensure(size * 1.3 * 3);   // keep headings with following content
  wrap(kBold, size, text, 0);
}
void PdfDocument::paragraph(const std::string& text) { wrap(kHelv, 10, text, 0); }
void PdfDocument::mono(const std::string& text) { wrap(kCourier, 8.5, text, 0); }
void PdfDocument::keyValue(const std::string& key, const std::string& value, const std::string& basis) {
  std::string v = value.empty() ? "(unavailable)" : value;
  if (!basis.empty()) v += "  [" + basis + "]";
  wrap(kHelv, 10, sanitize(key) + ": " + v, 14, 0);
}
void PdfDocument::spacer(int n) { for (int i = 0; i < n; ++i) { ensure(8); pages_.back().y += 8; } }
void PdfDocument::pageBreak() { pages_.push_back({{}, kTop}); }
int PdfDocument::pageCount() const { return static_cast<int>(pages_.size()); }

void PdfDocument::table(const std::vector<std::string>& header, const std::vector<std::vector<std::string>>& rows, const std::vector<int>& widths) {
  auto fmt = [&](const std::vector<std::string>& cells) {
    std::string line;
    for (std::size_t i = 0; i < widths.size(); ++i) {
      std::string c = i < cells.size() ? sanitize(cells[i]) : std::string();
      std::size_t w = static_cast<std::size_t>(widths[i]);
      if (c.size() > w) c = c.substr(0, w > 3 ? w - 3 : w) + (w > 3 ? "..." : "");
      c.resize(w, ' ');
      line += c + (i + 1 < widths.size() ? " " : "");
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    return line;
  };
  add(kCourier, 8, fmt(header));
  add(kCourier, 8, std::string(std::min<std::size_t>(fmt(header).size(), 110), '-'));
  for (auto& r : rows) add(kCourier, 8, fmt(r));
}

std::string PdfDocument::finish() const {
  std::vector<std::string> objs;                 // object bodies, index = object number - 1
  const int nPages = static_cast<int>(pages_.size());
  auto pageObj = [&](int i) { return 6 + 2 * i; };        // page object numbers (1-based): 6,8,10...
  objs.resize(5 + 2 * static_cast<std::size_t>(nPages));
  objs[0] = "<< /Type /Catalog /Pages 2 0 R >>";
  std::string kids;
  for (int i = 0; i < nPages; ++i) kids += std::to_string(pageObj(i)) + " 0 R ";
  objs[1] = "<< /Type /Pages /Kids [ " + kids + "] /Count " + std::to_string(nPages) + " >>";
  objs[2] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>";
  objs[3] = "<< /Type /Font /Subtype /Type1 /BaseFont /Courier /Encoding /WinAnsiEncoding >>";
  objs[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>";
  for (int i = 0; i < nPages; ++i) {
    std::string cs = "BT\n";
    char buf[160];
    double yy = kTop;      // running top offset used while laying out
    for (const auto& l : pages_[static_cast<std::size_t>(i)].lines) {
      yy += l.size * 1.3;
      std::snprintf(buf, sizeof buf, "/F%d %.1f Tf 1 0 0 1 %.1f %.1f Tm (", l.font, l.size, kMargin + l.indent, kH - yy);
      cs += buf + escape(l.text) + ") Tj\n";
    }
    // footer
    std::snprintf(buf, sizeof buf, "/F1 8 Tf 1 0 0 1 %.1f 30 Tm (", kMargin);
    cs += buf + escape(footer_) + ") Tj\n";
    std::snprintf(buf, sizeof buf, "/F1 8 Tf 1 0 0 1 %.1f 30 Tm (Page %d of %d) Tj\n", kW - kMargin - 52, i + 1, nPages);
    cs += buf;
    cs += "ET\n";
    objs[static_cast<std::size_t>(pageObj(i)) - 1] =
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R >> >> /Contents " + std::to_string(pageObj(i) + 1) + " 0 R >>";
    objs[static_cast<std::size_t>(pageObj(i))] = "<< /Length " + std::to_string(cs.size()) + " >>\nstream\n" + cs + "endstream";
  }
  std::string info = "<< /Title (" + escape(title_) + ") /Creator (RecoverX) /Producer (RecoverX report writer) >>";
  objs.push_back(info);
  const int infoNum = static_cast<int>(objs.size());

  std::string pdf = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
  std::vector<std::size_t> offsets;
  for (std::size_t i = 0; i < objs.size(); ++i) {
    offsets.push_back(pdf.size());
    pdf += std::to_string(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
  }
  std::size_t xref = pdf.size();
  char b[64];
  pdf += "xref\n0 " + std::to_string(objs.size() + 1) + "\n0000000000 65535 f \n";
  for (auto o : offsets) { std::snprintf(b, sizeof b, "%010zu 00000 n \n", o); pdf += b; }
  pdf += "trailer\n<< /Size " + std::to_string(objs.size() + 1) + " /Root 1 0 R /Info " + std::to_string(infoNum) + " 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
  return pdf;
}

}  // namespace rx
