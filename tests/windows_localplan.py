"""Verify local clip commands at the portable assistant's JSON worker entry point."""
import json
import subprocess
import sys


def main(worker):
    project = {
        "assets": [{"id": "a", "kind": "video", "hasAudio": True},
                   {"id": "still", "kind": "image"}],
        "clips": [{"id": "two", "track": "video", "startMs": 2000, "durationMs": 5000,
                   "inMs": 400, "speed": 2, "assetId": "a"},
                  {"id": "one", "track": "video", "startMs": 0, "durationMs": 2000, "assetId": "a"},
                  {"id": "music", "track": "audio", "startMs": 0, "durationMs": 4000, "audioEffects": ["room"], "assetId": "a"},
                  {"id": "noSound", "track": "video", "startMs": 7000, "durationMs": 1000, "assetId": "still"},
                  {"id": "stem", "track": "audio", "startMs": 5000, "durationMs": 1000,
                   "audioStem": "vocals", "assetId": "a"}]}
    def check(prompt, expected, **fields):
        request = dict(op="plan", prompt=prompt, project=project, playheadMs=1200, connection={"kind": "local"})
        request.update(fields)
        response = subprocess.run([worker], input=json.dumps(request).encode(), capture_output=True, timeout=10, check=True)
        output = json.loads(response.stdout)
        assert output.get("commands") == expected, (prompt, expected, output)
    def edit(kind, clip, **fields):
        return [dict(type=kind, clipId=clip, **fields)]

    check("给选中片段加回声，然后添加颤音", [
        *edit("setAudioEffects", "music", audioEffects=["room", "echo"]),
        *edit("setAudioEffects", "music", audioEffects=["room", "echo", "tremolo"])], selectedClipId="music")
    check("取消混响", edit("setAudioEffects", "music", audioEffects=[]), selectedClipId="music")
    check("音色改成机器人", edit("setAudioEffects", "music", audioTimbre="robot"), selectedClipId="music")
    check("旋转90度", edit("setTransform", "one", rotation=90))
    check("缩放到125％", edit("setTransform", "one", scaleX=1.25, scaleY=1.25))
    check("取消镜像", edit("setTransform", "one", flipX=False))
    check("高光调到30", edit("setAdjustments", "one", highlights=30))
    check("阴影调到-20", edit("setAdjustments", "one", shadows=-20))
    check("锐化到-10", [])
    check("角度旋转90度", [], selectedClipId="music")
    check("不要添加回声", [])
    check("加回声", [], selectedClipId="noSound")
    check("调成暖色", edit("setLook", "one", preset="warm"))
    check("分离音频", edit("detachAudio", "one"))
    check("音画分离", [], selectedClipId="music")
    check("分离人声", edit("separateVocals", "one", keep="both"))
    check("仅保留人声", edit("separateVocals", "music", keep="vocals"), selectedClipId="music")
    check("提取伴奏", edit("separateVocals", "two", keep="backing"), selection={"clipId": "two"})
    check("分离人声", [], selectedClipId="stem")
    check("分离音频", [], selectedClipId="noSound")
    check("不要分离原声", [])
    check("在3.5秒切开", edit("split", "two", atMs=3500))
    check("在2秒分割", [])
    check("分割", edit("split", "one", atMs=1200))
    check("第二段视频保留最后1.5秒", edit("trim", "two", inMs=7400, durationMs=1500))
    check("把选中片段移到4秒", edit("move", "music", startMs=4000), selectedClipId="music")
    check("选中片段音量调到50%", edit("volume", "music", volume=.5), selectedClipId="music")
    check("音量调到+6分贝", edit("volume", "one", volumeDb=6))
    check("淡入0.3秒淡出0.7秒", edit("setFade", "one", fadeInMs=300, fadeOutMs=700))
    check("音轨淡出0.5秒", edit("setAudioFade", "music", audioFadeOutMs=500))
    check("选中视频速度调到20倍", [], selectedClipId="one")
    check("删除这段", edit("remove", "one"))
    check("删除选中的项目", [], selectedClipId="one")
    check("旁白内容：删除这段", [dict(type="narrate", text="删除这段", startMs=1200, durationMs=3000)])
    evidence = [dict(assetId="a", analysis=dict(segments=[
        dict(startMs=2400, endMs=6400, sampleMs=3500, description="折一只纸船。")]))]
    check("根据画面加旁白", [dict(type="narrate", text="折一只纸船。", startMs=3000,
                             durationMs=2000, caption=True)], analysis=evidence)
    work = [dict(type="move", clipId="two", startMs=0),
            dict(type="narrate", text="保留", rateWPM=200, caption=True), dict(type="export")]
    check("剪短", [work[0], dict(type="subtitle", text="保留"), work[2]], isSteering=True,
          guidance=[dict(text="只要字幕")], remainingCommands=work)
    check("剪短", [work[0], dict(work[1], text="新文案", rateWPM=145)], isSteering=True,
          guidance=[dict(text="结尾语速慢一些，不用导出"), dict(text="最后一句改成新文案")], remainingCommands=work)
    print("Windows local planner clip and steering checks passed")


if __name__ == "__main__":
    main(sys.argv[1])
