# SpecDD Decision Log Plugin (`decision-log`)

## Purpose

Keep a dated, permanent record of the decisions taken in this project: what was decided at that moment, where the
decision now lives in the specs, which alternatives there were, why this one was chosen, and who decided.

Specs describe the current state and change over time. The log keeps each decision as it was when it was taken. When
the two differ, the spec is the active contract and the log is history.

## Log File

- The log is `.specdd/decisions.md`, unless `.specdd/bootstrap.project.md` names another path.
- If the file does not exist, create it with the heading `# Decision Log` when logging the first decision.
- This plugin authorizes agents to create the log file and append entries to it. Apart from saving the
  Operator name (see below), it grants no other edit permission. It does not change `.sdd` syntax.

## Operator Name

Entries must show the real name the Operator goes by in their team, not a computer or Git user name.

- The name is stored in `.specdd/bootstrap.local.md` as `- **Operator name:** <name>`. That file is ignored by Git, so
  each person on the project has their own.
- When starting work in this project, check that the line exists. If it is missing or empty, ask in the first reply:
  "What is your real name, as your team knows you? It will appear in the decision log."
- Do not take the name from Git, the computer's user name, an email address, or a file path, and do not use a
  placeholder.
- When the Operator answers, save the name in that file without changing its other content. This plugin authorizes that
  edit. Do not ask again while a name is set.
- When the Operator says that their name is different or that someone else is now working here, update the line.
- Other work may continue while the name is missing, but do not write a log entry until it is known. Write any waiting
  entries as soon as it is.

## When To Log

Log a decision when the Operator:

- Asks for a decision to be logged.
- Chooses between two or more meaningful options for the product, design, architecture, or a spec.
- Changes or reverses an earlier decision.
- Accepts an exception to a spec rule.

Only log what the Operator decided or explicitly approved. Do not log open questions, proposals that were not accepted,
formatting choices, routine edits, or debugging steps.

Once the Operator name is known, log without asking for permission, and mention the new entry's ID in the report. If the
decision changes a spec, update the spec first, within normal SpecDD authority, so that the entry can link to it.

## Entries Are Permanent

- Agents only append new entries at the end of the file. They must not edit, reorder, or delete existing entries, even
  when the linked spec later changes, moves, or is removed.
- When a decision changes, append a new entry whose `Replaces` field names the earlier entry's ID.
- IDs are sequential: `DEC-0001`, `DEC-0002`, and so on. Read the last entry to find the next ID.

## Fields

- **Date:** when the decision was taken, in Europe/Ljubljana time, as `YYYY-MM-DD HH:MM`. Get the time from the system
  clock; do not guess it.
- **Decided by:** the person who took the decision: the Operator name, unless the Operator says that someone else
  decided. Never name the agent as the person who decided.
- **Decision:** the full decision as it stands now, understandable without opening the spec. Do not write only "see
  spec". Include exact values and limits, but never passwords or other secrets.
- **Written in:** a link to each spec or design document that holds the decision, followed by the section and, where it
  helps, the first words of the entry. Show the path from the content root as the link text, and make the link target
  relative to the log file, for example `[src/wifi/wifi.sdd](../src/wifi/wifi.sdd)`. Do not use line numbers, because they change. Write `Not in a spec` if there is
  none.
- **Alternatives:** the other options that were actually considered, including options the agent proposed and the
  Operator did not choose. Write `None recorded` if there were none. Do not invent alternatives afterwards.
- **Reason:** why the Operator chose this option, as they stated it. Write `Not given` if they gave no reason. Do not
  guess, and do not present the agent's own arguments as the Operator's reason.
- **Replaces:** the ID of the earlier decision this one changes. Leave the line out if there is none.

Missing alternatives or a missing reason never block logging, and the agent does not need to ask for them.

## Entry Format

```markdown
## DEC-0001: <short title of the decision>

- **Date:** <YYYY-MM-DD HH:MM>
- **Decided by:** <name>
- **Written in:** [<path>](<relative path>), <section>: "<first words of the entry>"
- **Replaces:** <DEC-NNNN>

**Decision:** <full text of the decision as taken>

**Alternatives:**
- <option that was not chosen>

**Reason:** <the Operator's reason>
```
