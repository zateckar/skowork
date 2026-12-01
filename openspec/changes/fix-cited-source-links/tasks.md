## 1. Opening

- [x] 1.1 The `sources.open` RPC opens `mail:`/`calendar:` references in Outlook, `teams:` references in Teams and indexed files as before, and fails with a reason otherwise. The reference parsing is pure and unit tested.
  Status: done 1.12.2026; SourceRefs.MailCalendarTeamsThreadWebAndFiles (`base/source_ref.h`).
- [x] 1.2 Generated-surface citations, the sources under an answer and the Agenda's Open source use it; a failure is shown with `show_error`. Shell test.
  Status: done 1.12.2026. Each place calls `Shell::open_source`. A failure is shown in a dialog ("Source not available" with the reason), because the Shell has no `show_error`. ShellFeed.CitedSourceThatCannotOpenShowsWhy.

## 2. Presentation

- [x] 2.1 Component citations are one wrapping row of compact links with the source's date. UI test and a render check.
  Status: done 1.12.2026; UiGeneratedCitations.* (four tests updated to the row). Checked on the user's "Review: Aktivace majetku" Thread instead of offscreen. The component citations read "[16] Aktivace majetku · 30.11.2026" in one row, and the answer's source list is compact too.

## 3. Checks

- [x] 3.1 Client tests; `openspec validate --all --strict`; open a cited mail on real data.
  Status: done 1.12.2026; ui_tests 131 and 90 win_tests (Ui*, ShellFeed*, ShellAgenda*, ShellGolden*) pass, and ui_strings_check passes. On the user's data, `sources.open` with a cited `mail:` reference opened "Aktivace majetku - Message (HTML)" in Outlook. Not checked on real data: opening a Teams conversation (`msteams:` deep link).
