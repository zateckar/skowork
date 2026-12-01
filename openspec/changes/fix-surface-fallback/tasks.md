## 1. Fallback

- [x] 1.1 `ui::generated_surface_readable` turns every closed `skowork-ui` fence whose body is a JSON object into readable Markdown; the feed uses it when it cannot show the surfaces of a finished answer. Tests: GeneratedSurface (labels, tasks with detail and due, tables, no JSON), ShellFeed (a report block with an unknown field shows no JSON).
  Status: done 1.12.2026; GeneratedSurface.ReadableFallbackForABlockThatCannotBeShown. The feed path was checked in an offscreen render of a Daily report with an unknown task field rather than a shell test. The render showed headings, bulleted entries with dates and details, in-window links and no JSON.

## 2. Report

- [x] 2.1 The Daily report's instructions ask for nothing before the report. Test in report_tests.
  Status: done 1.12.2026; DailyReportCore.WrittenInTheWindowsLanguageWithAgendaLinks checks "Write nothing before the report".

## 3. Checks

- [x] 3.1 Render the 0.2.0-style invalid report offscreen and review it; client tests; `openspec validate --all --strict`.
  Status: done 1.12.2026; ui_tests 130, report_tests 6, triage_tests 16, agenda_tests 19 and 353 win_tests (Ui*, ShellFeed*, ShellGolden*, EventTriage*, Run*, Triage*, Inbox*) pass.
