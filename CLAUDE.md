# drumlogue tools

Everything for the Korg drumlogue is in this one repo, on `main`:

| Folder | What it is |
|---|---|
| the top folder, `tools/`, `docs/` | The Python tool: plays and controls the drumlogue, captures and matches beats |
| `units/` | Snap, a synth that runs on the drumlogue, and the library and load check every unit is made with |
| `plugin/` | Drum Player, the plugin that plays the beats from a DAW. Build and test it from inside `plugin/` |

## This repo is public
- Beats taken from records and listening notes never go in it. They live in `dna/private/` and `notes/`, which git
  ignores. Never add either with `git add -f`.
- No song, artist, label or playlist names: not in files, code, commit messages or branch names. Beats are numbers.
- Nothing about one person's computer, addresses or folders. Those go in settings.
- Read each commit for this before pushing.

## How it plays
- Everything the player and the plugin play comes from the beat file. No made-up patterns, no chance. If the file
  doesn't have something, leave it out.
- Load the program first, then set the knobs: knob changes are lost when a program loads.
- Always leave the drumlogue silent, also after an error or Ctrl-C.
- Never write to the drumlogue's drive, or save over a slot, without the owner's plain yes. Never touch program E01.

## Units that run on the drumlogue
- A unit must stop working when nobody is playing. It is called 750 times a second all day, and the chip gets hot.
- Build only with `units/build.sh`. It runs the check, and gives no file without a pass. Never loosen a limit or skip the
  check to get one through: fix the unit, with `units/lib/Rest.h`.
- Check any unit from elsewhere with `units/check.sh` before it goes near the drumlogue.
- Numbers about the machine live in `units/lib/machine.json` only.

## Tests
- The tool: `~/.venvs/midi/bin/python tests/test_drumlogue.py`, and the others in `tests/`. No drumlogue needed.
- The units' check: `units/check.sh --prove`, after changing anything in `units/lib/` or `units/check/`.
- The plugin: see `plugin/CLAUDE.md`.

## Branches

One job, one branch, and every job has an end. Asked for on 31 December 2026, when 405 branches had built up.

1. **Look before starting.** `git fetch --prune`, then
   `git branch -r --no-merged origin/main --sort=-committerdate | head -5`. If a job there isn't finished, say so in one
   line and ask whether to finish it first. `*-next`, `results`, `test-results` and `linux-results` don't count.
2. **One branch for the whole job,** made from `main`. Each step is a commit on it, never a new branch. Never edit on
   `main` or a `-next` branch. Only a small fix or a change of wording can go straight to `main`.
3. **"It works" is the end of the job.** When the owner says so, finish it there and then: run the tests, merge to
   `main`, push, and delete the branch on GitHub and here. Don't start the next thing first.
4. **Not wanted? Close it too.** Write one line on what was tried and why it was dropped, then ask before deleting.
5. **Delete a branch only if all of it is in `main`:** `git merge-base --is-ancestor origin/<branch> origin/main`.
   Being inside another branch isn't enough. If it isn't in `main`, ask first.

New ideas in the middle of a job go in a note or an issue, not on a branch. An agent that isn't able to delete branches
on GitHub gives the owner the command, as part of finishing.
