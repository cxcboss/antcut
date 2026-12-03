"""Synthesize a local reference with mlx-audio 0.6.9. Protocol: JSON on stdin."""

import json
import re
import sys
from pathlib import Path

import mlx.core as mx
import numpy as np
import soundfile as sf
from mlx_audio.tts.utils import load_model
from mlx_audio.utils import load_audio


def passages(text, limit=110):
    """Prefer sentence boundaries and keep generated context bounded for long scripts."""
    pending = ""
    for sentence in re.split(r"(?<=[。！？!?；;])|\n+", text):
        sentence = sentence.strip()
        if not sentence:
            continue
        if pending and len(pending) + len(sentence) > limit:
            yield pending
            pending = ""
        while len(sentence) > limit:
            candidates = [m.end() for m in re.finditer(r"[，、,：:\s。！？!?；;]", sentence[:limit])]
            cut = candidates[-1] if candidates and candidates[-1] >= limit // 3 else limit
            yield sentence[:cut].strip()
            sentence = sentence[cut:].strip()
        if pending and sentence and pending[-1].isascii() and sentence[0].isascii():
            pending += " "
        pending += sentence
    if pending:
        yield pending


def synthesize(request):
    model = load_model(Path(request["model"]))
    if model.config.tts_model_type != "base" or model.speaker_encoder is None:
        raise ValueError("音色克隆需要含说话人编码器的 Qwen3-TTS Base 模型")
    excerpt_ms = request.get("excerptMs", 0)
    reference = load_audio(
        request["reference"], sample_rate=model.sample_rate,
        duration=excerpt_ms / 1000 if excerpt_ms else None,
    )
    if len(reference) < model.sample_rate or float(mx.max(mx.abs(reference)).item()) < 0.001:
        raise ValueError("参考录音过短或没有可用人声，请选择清晰的人声片段")

    # An absent transcript selects the real speaker encoder (x-vector conditioning),
    # without pulling a separate speech recognition model or inventing a transcript.
    transcript = request.get("transcript", "").strip() or None
    if transcript and not model.speech_tokenizer.has_encoder:
        raise ValueError("本地模型缺少参考语音分词器，请重新安装音色模型")
    mx.random.seed(42)
    with sf.SoundFile(request["output"], "w", model.sample_rate, 1, subtype="PCM_16") as output:
        for index, text in enumerate(passages(request["text"], limit=160 if request.get("fast") else 110)):
            if index:
                output.write(np.zeros(round(model.sample_rate * 0.14), dtype="float32"))
            budget = max(100, min(2048, 18 * len(text) + 48))
            written = 0
            for reply in model.generate(
                text=text, lang_code="Chinese", ref_audio=reference, ref_text=transcript,
                temperature=0.8, max_tokens=budget, verbose=False,
            ):
                if reply.token_count >= budget:
                    raise ValueError("模型未在时长上限内读完这段文案，请尝试缩短句子")
                audio = np.asarray(reply.audio, dtype="float32").reshape(-1)
                if not audio.size or not np.isfinite(audio).all() or np.max(np.abs(audio)) < 0.001:
                    raise ValueError("模型没有生成人声，请检查参考录音")
                output.write(audio)
                written += len(audio)
            if not written:
                raise ValueError("本地模型没有返回音频")
        if not output.tell():
            raise ValueError("配音文案为空")
    return {"modelPeakMemoryGB": round(mx.get_peak_memory() / 1e9, 3)}


if __name__ == "__main__":
    try:
        request = json.load(sys.stdin)
        result = synthesize(request)
        Path(request["report"]).write_text(json.dumps(result), encoding="utf-8")
    except Exception as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
