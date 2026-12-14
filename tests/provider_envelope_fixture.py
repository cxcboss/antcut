"""Test-only synthetic helper-protocol envelope.

This is not a production projector. It seals known invented fixture fields for
direct helper protocol tests that deliberately bypass Studio. Real scope and
privacy projection are exercised separately through Studio's native C++ gate.
"""
import copy
import hashlib
import json


def seal_fixture(request, payload=None):
    request = copy.deepcopy(request)
    if payload is None:
        # Direct protocol fixtures use only these constructed, non-private
        # fields. Never copy their deliberately injected history/conversation,
        # arbitrary library, settings or paths into the envelope.
        keys = ("prompt", "executionMode", "requiresTimelineEdit", "selectedClipId",
                "selectedClipIds", "playheadMs", "verifiedSteps", "technicalReview",
                "sourceStudy", "creativeAuthority", "creativeStudyOnly", "readEvidence",
                "typedIntentContract", "analysis", "style", "pendingExport")
        payload = {k: request[k] for k in keys if k in request}
        if "project" in request:
            project = request["project"]
            clean = {k: project[k] for k in ("id", "revision", "width", "height", "fps")
                     if k in project}
            clean["assets"] = [{k: row[k] for k in ("id", "editRef", "kind", "durationMs", "name", "hasAudio")
                                if k in row} for row in project.get("assets", [])]
            clean["clips"] = [{k: row[k] for k in ("id", "editRef", "assetId", "track", "startMs", "inMs",
                                                   "durationMs", "volume", "text", "speed", "sourceDurationMs")
                               if k in row} for row in project.get("clips", [])]
            payload["project"] = clean
    def without_private(value):
        if isinstance(value, list): return [without_private(x) for x in value]
        if isinstance(value, dict):
            forbidden = {"path","filepath","proxypath","sourcepath","folderpath","apikey","authorization","credentials","credential","token",
                         "password","sha256","sourcekey","contentsignature","signature","references","history","conversation","memories"}
            return {k: without_private(v) for k,v in value.items() if k.replace("_","").lower() not in forbidden}
        return value
    payload = without_private(dict(payload))
    payload.setdefault("prompt", request.get("prompt", ""))
    request.setdefault("prompt", payload["prompt"])
    raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    request["providerEnvelope"] = {
        "version": 1, "payloadJson": raw, "sha256": hashlib.sha256(raw.encode()).hexdigest()
    }
    return request
