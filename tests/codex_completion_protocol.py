"""Actual Swift Codex-provider process path with a fully offline fixture CLI."""
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import subprocess
import sys

from provider_completion_protocol import BASE, ONE, SIXTEEN, completion, assert_retry
from provider_envelope_fixture import seal_fixture


def main(helper):
    with TemporaryDirectory(prefix="antcut-codex-completion-") as folder:
        root = Path(folder)
        cli = root / "offline-fixture"
        cli.write_text("""#!/usr/bin/env python3
import json, pathlib, sys
root=pathlib.Path(__file__).parent
saved=root/"calls.jsonl"
old=saved.read_text().splitlines() if saved.exists() else []
body=json.load(sys.stdin)
config=next(a for a in sys.argv if a.startswith("model_instructions_file="))
policy=pathlib.Path(json.loads(config.split("=",1)[1])).read_text()
with saved.open("a") as f:f.write(json.dumps({"input":body,"system":policy},ensure_ascii=False)+"\\n")
responses=json.loads((root/"responses.json").read_text())
reply=responses[min(len(old),len(responses)-1)]
pathlib.Path(sys.argv[sys.argv.index("-o")+1]).write_text(json.dumps(reply,ensure_ascii=False))
print(json.dumps({"type":"turn.completed","usage":{"input_tokens":7,"cached_input_tokens":1,"output_tokens":3}}))
""", encoding="utf-8")
        cli.chmod(0o700)
        cases = []
        for case, responses, extra in [
            ("real-correction", [completion("passed", SIXTEEN), completion("needsChanges", [ONE])], {}),
            ("repeat-malformed-no-cache", [completion("passed", SIXTEEN), completion("needsChanges", [])], {}),
            ("typed-single-no-cache", [completion("needsChanges", []), completion("needsChanges", [ONE])],
             {"typedIntentContract": {"mode":"bound", "nativeCommands":[ONE]}}),
            ("valid-passed", [completion("passed", [])], {}),
        ]:
            journal=root/"calls.jsonl"
            if journal.exists():
                journal.unlink()
            (root/"responses.json").write_text(json.dumps(responses,ensure_ascii=False),encoding="utf-8")
            cache=root/case;cache.mkdir()
            request={**BASE, "prompt":"把选中片段的音量调到50%。", "selectedClipId":"synthetic-c",
                     "connection":{"kind":"codex","cliPath":str(cli),"model":"fixture"},
                     "cacheDir":str(cache),"planRequestId":case, **extra}
            result=json.loads(subprocess.check_output([str(helper)],input=json.dumps(seal_fixture(request),ensure_ascii=False).encode(),timeout=25))
            seen=[json.loads(line) for line in journal.read_text().splitlines()]
            for call in seen:
                assert call["input"]["executionMode"]=="verify" and call["input"]["project"]
                assert "completionCheck" in call["system"], "volume shortcut bypassed verification"
            records=list(cache.glob("codex-plans-v1/*.json"))
            if case=="real-correction":
                assert_retry(result,seen,"completion_commands_inconsistent","passed",16)
                assert result["commands"]==[ONE] and result["completionCheck"]["status"]=="needsChanges"
            elif case=="repeat-malformed-no-cache":
                assert_retry(result,seen,"completion_commands_inconsistent","passed",16)
                assert "error" in result and "commands" not in result and result["planChecks"][1]["retry"] is False
                assert not records, "malformed response was cached"
            elif case=="typed-single-no-cache":
                assert len(seen)==1 and "error" in result and "commands" not in result
                assert result["planChecks"][0]["retry"] is False and not records
            else:
                assert len(seen)==1 and result["commands"]==[] and result["completionCheck"]["status"]=="passed"
            cases.append({"case":case,"requests":len(seen),"checks":result["planChecks"],"cacheRecords":len(records)})
        print(json.dumps({"cases":cases,"count":len(cases),"scope":"actual helper with offline fake CLI, no external model"},ensure_ascii=False))


if __name__=="__main__":
    main(Path(sys.argv[1]).resolve(strict=True))
