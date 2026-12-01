## 1. Surfaces

- [x] 1.1 No visible template header; the surface name carries template and title (D1). Rhythm values (D2). Tests: UiGeneratedContent names and layout.
  Status: done 1.12.2026; UiGeneratedContent.DisplayComponentsAreNamedAndActLocally, EveryTemplateRendersInBothThemes, ShellFeed.DisplayOnlySurfaceRendersWithTheSettingOff.
- [x] 1.2 Task rows as links, marks by state, detail and owner, uniform row height (D3); long lists with Show N more (D4). Tests in elements_test.
  Status: done 1.12.2026; UiGeneratedContent.TaskRowsShareTheirRhythmAndLongListsShowMore.
- [x] 1.3 Tables: shared inset, numeric columns right-aligned, row lines, filter only above 10 rows (D5). Tests.
  Status: done 1.12.2026; UiGeneratedTable.SortAndFilterKeepLocalStateAcrossRebuild, UiGeneratedCitations.TableCellReferencesAppearNextToTheirValue.
- [x] 1.4 Charts and diagrams: drawn labels and values, inset points, no visible data lists, centred node labels (D6). Tests.
  Status: done 1.12.2026; UiGeneratedChart.ShowsDataAndUnitsAsAccessibleTextAlongsideTheVisual, UiGeneratedDiagram.CyclesAndSelfEdgesHaveReadableAlternatives, UiAutomation.GeneratedVisualsExposeTheirDataAndControls.
- [x] 1.5 Fields: select as radio buttons, whole-number slider values, no placeholder (D7). Tests.
  Status: done 1.12.2026; UiGeneratedField.SelectionSwitchAndTextOnlyChangeTheLocalDraft (radio role, selection pattern, no unchoosing). The slider and placeholder were checked in the offscreen render only.

## 2. Markdown and feed

- [x] 2.1 Markdown list and block spacing, accent task boxes, table alignment (D8). Tests.
  Status: done 1.12.2026; Markdown.TableCellsKeepTheirAlignment; spacing and the task box colour were checked in the offscreen render and the thread feed golden.
- [x] 2.2 Show details only with reasoning or tool calls; Activity rail opens itself only with subagent Runs (D9). Shell tests.
  Status: done 1.12.2026; ShellFeed.PlainAnswerOffersNoShowDetails, ShellLayout.WideWindowShowsThreePanesAndADockedRail, ShellRail.ParallelSubagentsAreOneGroupAndTranscriptsLoadOnFirstExpand.
- [x] 2.3 Approval card argument order and names, reason as a sentence with the rule in the tooltip (D10). Shell test.
  Status: done 1.12.2026; ShellFeed.ApprovalCardListsMailArgumentsInMailOrder.
- [x] 2.4 `#/agenda/<item id>` opens and focuses the item (D11). Shell test.
  Status: done 1.12.2026; Routes.AgendaItem. Focusing the card is not covered by a test.

## 3. Templates and the Daily report

- [x] 3.1 Template instructions and examples with d.m.yyyy dates and 24-hour times; daily_report structure with one "Worth knowing" markdown, Agenda links and no title; report language from `ui.language` (D11). Tests for instructions and report_core.
  Status: done 1.12.2026; GeneratedSurface.ContentTemplatesAskForEuropeanDates, DailyReportCore.WrittenInTheWindowsLanguageWithAgendaLinks.

## 4. Checks

- [x] 4.1 Render every chat content type offscreen again and review each image; client tests; string check; `openspec validate --all --strict`; a Daily report on real data in a test build.
  Status: done 1.12.2026.
  - ui_tests 129 and report_tests 6 pass; ui_strings_check passes.
  - win_tests 1164 pass without Pipe.* and ComputerWin.*. Two tests fail outside this change: ShellDictation.DictateInsertsAtTheCaretEscapeDiscardsAndAvailability passes alone, and WithdrawalOutbox.SeparateProcessesPreserveEveryRemoval fails about half the time alone, in storage code this change does not touch.
  - Goldens refreshed after review: shell_thread_feed, shell_approval_card, shell_generated_image.
  - A Daily report written on real data with a test build had these features:
    - English (the window's language);
    - 24.11.2026-style dates;
    - "To act on" rows linking `#/agenda/<id>`;
    - one "Worth knowing" section;
    - 45 "Action required" rows shown as 8 with "Show 37 more".
  - Checked from images only: the model still sent a title, which the window does not show.
