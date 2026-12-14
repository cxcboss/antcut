# Role Universe v1: independent actual-source fixture (NOTRUN)

This is a test recipe, not source qualification results. No model dispatch or native
commit is wired by the pre-selection patch.

1. Create an isolated empty project with three distinct synthetic 4–8-second videos
   (e.g. colored tiles/moving geometry), canonical PCM audio (full voice duration 4s),
   authored SRT with two nonoverlapping cues, and a fourth unrelated video.
   Use actual encoder/importer, do not write catalog/producer rows yourself. Record
   actual file identities and decoded durations, with no user's files.
2. Enable the existing source recognition UI/local-kind flags. Use
   `Studio::prepareSourceRecognition` / `confirmSourceRecognition` (or the existing
   approved `reidentifyAllSource` entry), finish the real recognition queue;
   use `SourceRecognitionView::currentQueue` to obtain actual queue/generation and
   producer receipt/manifest closure. Require completed current queue and actual
   bounded raw visual observations, full verified PCM, authored cue producer.
3. Independently create typed native owner authorization in a test-only host
   fixture: exact current project, two candidate video IDs with finite source
   intervals containing genuine sample points, one full voice, one original SRT,
   two creative slots, same canvas and no export/music/generated additions. Use
   `RoleUniverse::destination` on the actual approved API connection/model.
   Persist owner/job exact authority+destination and ordinary active project
   certificate, stage `role_skeleton_prepare`, without final V2 native grant.
   The test fixture owns the explicit selection and current runtime lease; no
   natural-language authority is inferred by discovery.
4. Invoke `RoleUniverse::freeze` on the Store owner thread; run `verifyAsync`
   once and await it. Only then `qualified` returns the private sealed universe.
   Assert exact selected IDs including every candidate, only real in-scope samples,
   full voice duration, exact cue count/first/end; unrelated bin item absent;
   exact row/receipt pointers to actual producer and ledger. No provider calls,
   saved edit, native receipt, or new document revision.
5. Feed the actual qualified result and original authority to
   `RoleCompositionSkeleton::Frozen::freeze`. Inspect its opaque projection
   for exact source/slot/observation alias closure; only candidate ranges and
   measured point coordinates reach that shape. No names, paths, IDs, digests,
   SRT text, PCM transcript or other project history.
6. Independent negatives, using newly established real queue per necessary
   case: queue pointer/generation moved; receipt raw/derived/catalog change;
   unobserved authorized range; one unrelated slot ID; wrong actual audio
   role or partial voice duration; SRT cue beyond total; cancellation before
   worker, during full-byte holding, and after worker; modified native file
   bytes (including unselected-by-future-model candidate), changed actual
   content signature/row, wrong current destination/owner/project revision;
   a second verifyAsync on same Run; missing runtime lease/cold restart.
   Require empty qualified result, zero source disclosure, zero edits.
7. Existing exact native V2 fixtures must still produce their former receipt,
   authored literal/timecode, audio samples, undo/redo and cold behavior.
   No fake pre-plan schedule or modifications to the old exact V2 schedule
   validator are allowed. Future host/native stage hand-off must separately
   bind actual accepted subset to verified universe before existing commit.
