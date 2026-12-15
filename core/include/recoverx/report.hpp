#pragma once
// Examination / recovery reports (FR-REP-*): PDF for people, JSON and CSV for machines.
#include "recoverx/session.hpp"

namespace rx {

struct ReportData {
  SessionInfo session;
  std::vector<JobRecord> jobs;
  std::vector<AcquisitionRecord> acquisitions;
  std::vector<Finding> findings;
  std::vector<ExportRow> exports;
  std::vector<AuditEvent> audit;
  std::uint64_t auditBrokenAt = 0;       // 0 = hash chain intact
  std::string generatedAt;
  std::string generator;                 // "RecoverX <version>"
};

// Gathers everything about one session. Returns nullopt if the session does not exist.
std::optional<ReportData> collectReport(const SessionStore& store, const std::string& sessionId);

// Facts the report must always state (SRS 1.1, 9.1).
const std::vector<std::string>& reportLimitations();

// Machine-readable report: stable keys, schema id "recoverx.report/1".
std::string reportToJson(const ReportData& d);
// Findings as RFC 4180 CSV. Cells that a spreadsheet could execute as formulas are neutralised.
std::string findingsToCsv(const std::vector<Finding>& findings);
std::string csvEscape(const std::string& cell);

struct PdfOptions {
  std::size_t maxFindingRows = 400;      // the PDF lists the first N findings; JSON/CSV carry all
  std::size_t maxAuditRows = 400;
};
std::string reportToPdf(const ReportData& d, const PdfOptions& opt = {});

bool writeFileExclusive(const std::string& path, const std::string& bytes, std::string* err = nullptr);

}  // namespace rx
