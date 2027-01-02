---
name: wrapup
description: Wind down the session - record what was done and what's next in jumpring (jr), save what was learned, and say what's uncommitted. Use only when the user says they are ending or wrapping up the session, never on your own initiative.
argument-hint: "[anything to include]"
---

The user is about to end this session. Leave things so that the next session,
which knows nothing of this conversation, can pick up the work. Don't start new
work, and don't fix what you find along the way: record it.

If the user added something here, include it: $ARGUMENTS

1. **Items worked on.** For each jumpring item this session worked on, read it
   first (`jumpring show ID`), so you don't repeat what it already says. Then:
   - Finished, and the user agrees that it is: `jumpring done ID`. Work that is
     still waiting for the user's review, test or merge isn't finished.
   - Otherwise: `jumpring comment ID TEXT` with what was done, what's next, and
     any decision or dead end that isn't written down elsewhere. Say which
     branch or pull request the work is on.
   - Correct a title, summary or description that has become wrong, with
     `jumpring edit ID`. `-d` replaces the whole description, so keep the
     parts that still hold.
   - Unfinished work that has no item yet: add one, with the same content.
2. **Loose ends.** Add an item for each thing that came up and was put off:
   `jumpring add TITLE -s SUMMARY`, with `--note` for an idea or an annoyance
   that isn't work yet. First search for one or two key words of each, so
   nothing is added twice: `jumpring find WORD`. It finds the items that have
   every word you give, so fewer words find more. Try another word if the same
   thing could be called something else.
   Include what you noticed in passing but didn't mention, even if it has
   nothing to do with this session's work: a bug, a doc that's out of date,
   code that could be simpler. Say where it is and why it matters, and whether
   you checked it or only suspect it. Don't go looking for more now.
3. **What you learned.** If you keep memory notes, save what will matter in
   later sessions: the user's preferences and corrections, and surprises about
   the project or the machine. Correct or delete notes that this session proved
   wrong; don't only add. Leave out what the repo or the items already say.
4. **Unsaved work.** Run `git status` in every repo this session changed, not
   only the current one. Look for uncommitted files, unpushed commits and
   stashes. Report them; don't commit, push or discard anything. Mention
   programs you started that are still running.

If `jumpring` isn't installed or reports an error, say so, do the other steps,
and put what you would have recorded in your answer.

Skip a step that has nothing to record; a short session may need one comment.
Item IDs are private: never put them in commits, pull requests or files that
others can read.

End with a short summary:
- what you recorded, with item IDs
- what's uncommitted, unpushed or still running, and where
- any question only the user can answer
- **Next time:** the one thing to start with
