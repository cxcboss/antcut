//! V1 local single-clip targeting pilot. No allocation crosses the ABI. No I/O or mutations.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Clip {
    pub start_ms: i64,
    pub end_ms: i64,
    pub kind: u32,
    pub flags: u32,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Ctx {
    pub playhead_ms: i64,
    pub mark_start_ms: i64,
    pub mark_end_ms: i64,
    pub flags: u32,
    pub reserved: u32,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Out {
    pub tag: i32,
    pub index: i32,
    pub anchor: u32,
    pub lane: u32,
}
const OTHER: i32 = 0;
const OK: i32 = 1;
const MISSING: i32 = 2;
const AMBIG: i32 = 3;
const OOB: i32 = 4;
const UNKNOWN: i32 = 5;
const NONEDIT: i32 = 6;
const BAD: i32 = 7;
const DISABLED: i32 = 8;
const PROJECT_MANAGER: i32 = 9;
fn err(tag: i32, anchor: u32, lane: u32) -> Out {
    Out {
        tag,
        index: -1,
        anchor,
        lane,
    }
}
fn has(s: &str, words: &[&str]) -> bool {
    words.iter().any(|w| s.contains(w))
}
fn digit(c: char) -> Option<usize> {
    "零一二三四五六七八九"
        .chars()
        .position(|q| q == c)
        .or(if c == '两' { Some(2) } else { None })
}
fn number(s: &str) -> Option<usize> {
    if s.is_empty() {
        return None;
    }
    if s.bytes().all(|c| c.is_ascii_digit()) {
        return s.parse().ok();
    }
    if let Some((a, b)) = s.split_once('十') {
        let d = |t: &str| {
            if t.chars().count() == 1 {
                digit(t.chars().next()?)
            } else {
                None
            }
        };
        let tens = if a.is_empty() { 1 } else { d(a)? };
        let ones = if b.is_empty() { 0 } else { d(b)? };
        if tens == 0 || (!b.is_empty() && ones == 0) {
            return None;
        }
        return Some(tens * 10 + ones);
    }
    if s.chars().count() == 1 {
        digit(s.chars().next()?)
    } else {
        None
    }
}
fn ordinal(s: &str) -> Option<(usize, bool)> {
    let (p, t) = s.split_once('第')?;
    let n = t.find(['个', '段', '条', '支'])?;
    Some((number(&t[..n])?, p.ends_with("倒数")))
}
fn gate(s: &str) -> i32 {
    let verbs = [
        "删除",
        "移除",
        "静音",
        "裁成",
        "截成",
        "剪成",
        "保留",
        "截取",
        "音量",
        "分割",
        "切开",
        "移到",
        "移动到",
        "淡入",
        "淡出",
        "缩放",
        "镜像",
    ];
    if !has(s, &verbs) {
        return OTHER;
    }
    // Trash/restore are existing project-level operations. A match for the noun
    // "最近删除" in this narrow grammar is not a request to remove a timeline object.
    let clean = s.trim_end_matches(['。', '！', '!']);
    let whole_manager = !has(
        clean,
        &["然后", "并且", "；", ";", "，", ",", "。", "\n", "？", "?"],
    ) && (clean
        .strip_prefix("从最近删除恢复")
        .is_some_and(|name| !name.is_empty())
        || {
            let z = clean.strip_prefix("请").unwrap_or(clean);
            let z = z
                .strip_prefix('把')
                .or_else(|| z.strip_prefix('将'))
                .unwrap_or(z);
            ["当前项目", "这个项目", "当前草稿", "这个草稿", "本项目"]
                .iter()
                .filter_map(|noun| z.strip_prefix(noun))
                .any(|action| {
                    [
                        "移至最近删除",
                        "移到最近删除",
                        "移入最近删除",
                        "移动到最近删除",
                    ]
                    .contains(&action)
                })
        });
    if whole_manager {
        return PROJECT_MANAGER;
    }
    // These belong to separate workspace/content operations. Quoted destructive text can never
    // fall through into this selector. Non-timeline handlers remain responsible for their own payloads.
    if has(
        s,
        &[
            "项目名",
            "草稿名",
            "回收站",
            "项目文件夹",
            "从素材库",
            "记忆",
            "字幕内容",
            "字幕写",
            "旁白文案",
            "记住",
            "记一下",
            "命名为",
            "改名",
            "重命名",
        ],
    ) {
        return OTHER;
    }
    if has(
        s,
        &[
            "？",
            "?",
            "如何",
            "怎么",
            "能否",
            "能不能",
            "可否",
            "可以吗",
            "是否",
            "吗",
            "不要",
            "先别",
            "不用",
            "不必",
            "不许",
            "无需",
            "不想",
            "别删",
            "别动",
            "不能",
            "别剪",
            "别改",
            "别静音",
            "禁止",
            "并非",
        ],
    ) {
        return NONEDIT;
    }
    if has(
        s,
        &[
            "“", "”", "「", "」", "‘", "’", "\"", "『", "』", "然后", "并且", "同时", "接着",
            "分别", "或", "；", ";", "，", ",", "、", "\n",
        ],
    ) {
        return UNKNOWN;
    }
    // Multiple clauses/actions are not guessed. A single trailing punctuation mark is harmless.
    if s.trim_end_matches(['。', '!', '！']).contains('。') {
        return UNKNOWN;
    }
    if has(
        s,
        &[
            "所有",
            "其余",
            "剩下",
            "这些",
            "全片",
            "整段工程",
            "全部",
            "整片",
            "其他",
            "选区外",
        ],
    ) {
        return UNKNOWN;
    }
    // Leave multi-track/assistant authoring to its own route; this pilot only handles single-clip verbs.
    if has(
        s,
        &[
            "删除项目",
            "移除项目",
            "删除草稿",
            "删除风格",
            "删除素材目录",
            "从素材库移除",
            "保留人声",
            "保留背景声",
            "保留原声",
            "剪成短片",
            "剪成成片",
            "保留完整画面",
        ],
    ) {
        return OTHER;
    }
    OK
}
// Conservative lexical envelope: a role name, asset name, quoted string, conjunction, or
// unsupported modifier must never be silently interpreted as the currently selected item.
fn simple_vocabulary(mut s: &str) -> bool {
    const TOKENS: &[&str] = &[
        "剪紧一点",
        "播放头位置",
        "播放头",
        "选择的",
        "选中的",
        "选定的",
        "被选中",
        "选中",
        "选定",
        "选段",
        "标记范围",
        "标记内",
        "选区内",
        "选区里",
        "这个素材",
        "这条素材",
        "这份素材",
        "该素材",
        "当前",
        "从",
        "分割",
        "切开",
        "删除",
        "移除",
        "静音",
        "裁成",
        "截成",
        "剪成",
        "截取",
        "保留",
        "音量",
        "移动到",
        "移到",
        "淡入",
        "淡出",
        "缩放",
        "镜像",
        "倒数",
        "最后",
        "结尾",
        "末尾",
        "首段",
        "首个",
        "末段",
        "末镜头",
        "开头",
        "下一",
        "上一",
        "第一",
        "第",
        "最后",
        "视频",
        "片段",
        "镜头",
        "画面",
        "音乐",
        "音频",
        "音轨",
        "配乐",
        "字幕",
        "旁白",
        "配音",
        "原声",
        "原音",
        "素材",
        "麻烦",
        "给我",
        "请帮我",
        "请",
        "帮我",
        "把",
        "将",
        "里的",
        "的",
        "这",
        "那",
        "个",
        "支",
        "条",
        "段",
        "设为",
        "调到",
        "改为",
        "到",
        "成",
        "为",
        "在",
        "处",
        "秒",
        "。",
        "！",
        "!",
        "％",
        "%",
        "dB",
        "分贝",
        ".",
    ];
    while !s.is_empty() {
        let c = s.chars().next().unwrap();
        if c.is_ascii_digit() || "零一二三四五六七八九十两".contains(c) {
            s = &s[c.len_utf8()..];
            continue;
        }
        if let Some(t) = TOKENS.iter().find(|&&t| s.starts_with(t)) {
            s = &s[t.len()..]
        } else {
            return false;
        }
    }
    true
}
// "删除视频的原声" and "删除开头1秒" are not remove(clip). Enforce a complete noun phrase.
fn whole_clip_delete(s: &str) -> bool {
    let mut t = s.trim_end_matches(['。', '!', '！']);
    for p in ["麻烦", "请帮我", "请", "帮我", "给我", "把", "将"] {
        if let Some(r) = t.strip_prefix(p) {
            t = r
        }
    }
    t = match ["删除", "移除"]
        .iter()
        .find_map(|p| t.strip_prefix(p).or_else(|| t.strip_suffix(p)))
    {
        Some(t) => t,
        None => return false,
    };
    // Longest noun first: support the existing full video-clip alias without
    // broadening partial, original-audio or multi-target removal.
    let has_noun = [
        "视频片段", "视频", "镜头", "片段", "音频", "音轨", "音乐", "配乐", "字幕", "配音", "旁白", "画面",
    ]
    .iter()
    .find(|w| t.ends_with(**w));
    if let Some(n) = has_noun {
        t = t.strip_suffix(n).unwrap()
    }
    t = t.strip_suffix('的').unwrap_or(t);
    if t.is_empty() {
        return has_noun.is_some();
    }
    if has_noun.is_some() && ["开头", "结尾", "末尾"].contains(&t) {
        return true;
    }
    if [
        "选中",
        "选定",
        "选段",
        "当前",
        "这个",
        "这段",
        "最后一段",
        "最后一个",
        "最后一条",
        "首段",
        "末段",
        "末镜头",
        "下一段",
        "上一段",
        "下一个",
        "上一个",
        "下一条",
        "上一条",
        "该素材",
        "这份素材",
        "这个素材",
    ]
    .contains(&t)
    {
        return true;
    }
    t = t.strip_prefix("倒数").unwrap_or(t);
    let Some(t) = t.strip_prefix('第') else {
        return false;
    };
    let Some(n) = t.strip_suffix(['个', '段', '条', '支']) else {
        return false;
    };
    number(n).is_some()
}
fn position_token(s: &str) -> Result<(u32, usize), i32> {
    let nth = s.matches('第').count();
    let rels = [
        (&["下一段", "下一个", "下一条"][..], 3),
        (&["上一段", "上一个", "上一条"][..], 4),
        (
            &["最后一段", "最后一个", "最后一条", "末段", "末镜头"][..],
            2,
        ),
        (&["首段", "首个镜头"][..], 1),
    ];
    let starts = [
        "开头视频",
        "开头的视频",
        "开头镜头",
        "开头的镜头",
        "开头画面",
        "开头的画面",
    ];
    let ends = [
        "结尾视频",
        "结尾的视频",
        "末尾视频",
        "末尾的视频",
        "末尾镜头",
        "末尾的镜头",
        "结尾镜头",
        "结尾的镜头",
        "末尾的画面",
        "结尾的画面",
    ];
    let mut a = 0;
    let mut val = 0;
    if nth > 1 {
        return Err(AMBIG);
    }
    if nth == 1 {
        // 第1秒 is a timeline position, not the first clip.
        let tail = s.split_once('第').unwrap().1;
        let time_prefix = tail
            .chars()
            .take_while(|c| c.is_ascii_digit() || *c == '.')
            .collect::<String>();
        if time_prefix.is_empty() || !tail[time_prefix.len()..].starts_with('秒') {
            let (n, rev) = ordinal(s).ok_or(UNKNOWN)?;
            a = if rev { 2 } else { 1 };
            val = n;
        }
    }
    for (words, id) in rels {
        if has(s, words) {
            if a != 0 {
                return Err(AMBIG);
            }
            a = id;
            val = 1
        }
    }
    if a == 0 && s.starts_with("开头淡入") {
        a = 1;
        val = 1;
    }
    for (words, id) in [(&starts[..], 1), (&ends[..], 2)] {
        if has(s, words) {
            if a != 0 {
                return Err(AMBIG);
            }
            a = id;
            val = 1;
        }
    }
    if s.contains("倒数") && a != 2 {
        return Err(UNKNOWN);
    }
    // "保留最后1秒" describes a source range. Other unparsed leading/trailing
    // position words cannot default to an unrelated cursor/selection.
    if a == 0 && has(s, &["最后", "末尾", "开头", "结尾"]) {
        let modifier =
            has(s, &["保留最后", "保留末尾", "保留开头", "保留结尾"]) && s.contains("秒");
        if !modifier {
            return Err(UNKNOWN);
        }
    }
    if a == 0
        && has(
            s,
            &[
                "倒第",
                "下一",
                "上一",
                "前一个",
                "后一个",
                "最前",
                "末尾的",
                "最后的",
                "中间的",
                "旁边",
                "相邻的",
                "上上",
                "下下",
            ],
        )
    {
        return Err(UNKNOWN);
    }
    Ok((a, val))
}
fn lane(s: &str) -> Result<u32, i32> {
    let original = has(s, &["视频原声", "视频的原声", "视频里的原声", "视频原音"]);
    let mut lanes = Vec::new();
    if original || has(s, &["视频", "镜头", "画面"]) {
        lanes.push(1)
    }
    if has(s, &["音频", "音乐", "音轨", "配乐"]) {
        lanes.push(2)
    }
    if s.contains("字幕") {
        lanes.push(3)
    }
    if has(s, &["配音", "旁白"]) {
        lanes.push(4)
    }
    if lanes.len() > 1 {
        Err(AMBIG)
    } else {
        Ok(*lanes.first().unwrap_or(&0))
    }
}
fn split_coordinate(s: &str) -> Option<i64> {
    if !has(s, &["分割", "切开"]) {
        return None;
    }
    let pos = s.find("秒")?;
    let prefix = &s[..pos];
    let digits: String = prefix
        .chars()
        .rev()
        .take_while(|c| c.is_ascii_digit() || *c == '.')
        .collect::<String>()
        .chars()
        .rev()
        .collect();
    let x = digits.parse::<f64>().ok()?;
    if x.is_finite() && (0.0..=2_000_000.0).contains(&x) {
        Some((x * 1000.0).round() as i64)
    } else {
        None
    }
}
pub fn resolve(text: &str, clips: &[Clip], ctx: Ctx) -> Out {
    if text.len() > 8192 || clips.len() > 131072 || ctx.reserved != 0 || ctx.flags & !7 != 0 {
        return err(BAD, 0, 0);
    }
    let s: String = text
        .chars()
        .filter(|c| !matches!(c, ' ' | '\t' | '\u{3000}'))
        .collect();
    let gated = gate(&s);
    if gated != OK {
        return err(gated, 0, 0);
    }
    if clips
        .iter()
        .any(|c| c.start_ms < 0 || c.end_ms <= c.start_ms || c.flags & !7 != 0 || c.kind > 4)
    {
        return err(BAD, 0, 0);
    }
    if !simple_vocabulary(&s) {
        return err(UNKNOWN, 0, 0);
    }
    let kinds = [
        &["删除", "移除"][..],
        &["静音", "音量"],
        &["裁成", "保留", "截成", "剪成", "截取"],
        &["分割", "切开"],
        &["移到", "移动到"],
        &["淡入", "淡出"],
        &["缩放"],
        &["镜像"],
    ];
    if kinds.iter().filter(|w| has(&s, w)).count() != 1 {
        return err(UNKNOWN, 0, 0);
    }
    if has(&s, &["删除", "移除"]) && !whole_clip_delete(&s) {
        return err(UNKNOWN, 0, 0);
    }
    if s.matches("秒").count() > 1 {
        return err(UNKNOWN, 0, 0);
    }
    if has(&s, &["分割", "切开"]) && s.contains("秒") && !has(&s, &["在第", "在播放头"])
    {
        return err(UNKNOWN, 0, 0);
    }
    let (a, n) = match position_token(&s) {
        Ok(x) => x,
        Err(e) => return err(e, 0, 0),
    };
    let mut l = match lane(&s) {
        Ok(x) => x,
        Err(e) => return err(e, a, 0),
    };
    let src = ctx.flags & 1 != 0;
    let region = ctx.flags & 4 != 0;
    if region && (ctx.mark_start_ms < 0 || ctx.mark_end_ms <= ctx.mark_start_ms) {
        return err(BAD, 7, l);
    }
    if (has(&s, &["标记内", "选区内", "标记范围", "选区里"]) && !region)
        || (has(&s, &["这份素材", "这条素材", "这个素材", "该素材", "@"]) && !src)
    {
        return err(
            MISSING,
            if has(&s, &["标记内", "标记范围", "选区内", "选区里"]) {
                7
            } else {
                6
            },
            l,
        );
    }
    let explicitly_sel = has(&s, &["选中", "选段", "选定", "选择的"]);
    let selected: Vec<_> = clips
        .iter()
        .enumerate()
        .filter(|(_, c)| c.flags & 1 != 0)
        .map(|(i, _)| i)
        .collect();

    if has(
        &s,
        &["那个", "那一个", "这个", "这一个", "这段", "那段", "当前"],
    ) && !(selected.len() == 1 && ctx.flags & 2 == 0 || src || region)
    {
        return err(MISSING, 5, l);
    }
    if l == 0 && !src && !region {
        l = if a == 1 || a == 2 {
            1
        } else if selected.len() == 1 {
            clips[selected[0]].kind
        } else {
            1
        };
    }
    let mut list: Vec<usize> = (0..clips.len())
        .filter(|&i| {
            let c = clips[i];
            c.kind != 0
                && (l == 0 || c.kind == l)
                && (!src || c.flags & 4 != 0)
                && (!region || c.start_ms >= ctx.mark_start_ms && c.end_ms <= ctx.mark_end_ms)
        })
        .collect();
    list.sort_unstable_by_key(|&i| clips[i].start_ms);
    let fail = |tag, anchor| err(tag, anchor, l);
    let out = |i: usize, an: u32| {
        if clips[i].flags & 2 != 0 {
            fail(DISABLED, an)
        } else {
            Out {
                tag: OK,
                index: i as i32,
                anchor: an,
                lane: l,
            }
        }
    };
    // Timeline ordinals never derive a hidden order from array order among tied start positions.
    let point = |pos: usize, an: u32| {
        let i = list[pos];
        let at = clips[i].start_ms;
        if (pos > 0 && clips[list[pos - 1]].start_ms == at)
            || (pos + 1 < list.len() && clips[list[pos + 1]].start_ms == at)
        {
            fail(AMBIG, an)
        } else {
            out(i, an)
        }
    };
    if a == 1 || a == 2 {
        if n == 0 || n > list.len() {
            return fail(OOB, a);
        }
        let result = point(if a == 1 { n - 1 } else { list.len() - n }, a);
        if explicitly_sel
            && (result.tag != OK
                || selected.len() != 1
                || (ctx.flags & 2) != 0
                || selected[0] as i32 != result.index)
        {
            return fail(AMBIG, a);
        }
        return result;
    }
    let split_at = split_coordinate(&s);
    let use_sel = explicitly_sel || !(src || region || split_at.is_some() && a == 0);
    if use_sel && ((ctx.flags & 2) != 0 || (selected.len() == 1 && !list.contains(&selected[0]))) {
        return fail(MISSING, if a == 0 { 5 } else { a });
    }
    if use_sel && selected.len() > 1 {
        return fail(AMBIG, if a == 0 { 5 } else { a });
    }
    let sel = if use_sel {
        selected.first().copied()
    } else {
        None
    };
    if explicitly_sel && sel.is_none() {
        return fail(MISSING, 5);
    }
    let time = split_at.unwrap_or(ctx.playhead_ms);
    let at_head = || {
        let mut active = list
            .iter()
            .copied()
            .filter(|&i| clips[i].start_ms <= time && time < clips[i].end_ms);
        let one = active.next();
        if active.next().is_some() {
            Err(AMBIG)
        } else {
            Ok(one)
        }
    };
    if a == 3 || a == 4 {
        let anchor = match sel {
            Some(i) => i,
            None => match at_head() {
                Ok(Some(i)) => i,
                Ok(None) => return fail(MISSING, a),
                Err(e) => return fail(e, a),
            },
        };
        if clips[anchor].flags & 2 != 0 {
            return fail(DISABLED, a);
        }
        let idx = list.iter().position(|&i| i == anchor).unwrap();
        if point(idx, a).tag != OK {
            return fail(AMBIG, a);
        }
        let next = if a == 3 {
            idx.checked_add(1).filter(|&j| j < list.len())
        } else {
            idx.checked_sub(1)
        };
        return match next {
            Some(i) => point(i, a),
            None => fail(OOB, a),
        };
    }
    if let Some(i) = sel {
        return out(i, 5);
    }
    if src || region {
        let an = if src { 6 } else { 7 };
        return match list.len() {
            0 => fail(MISSING, an),
            1 => out(list[0], an),
            _ => fail(AMBIG, an),
        };
    }
    match at_head() {
        Ok(Some(i)) => out(i, 8),
        Err(e) => fail(e, 8),
        Ok(None) if list.len() == 1 => out(list[0], 9),
        _ => fail(MISSING, 8),
    }
}
/// # Safety
/// Non-empty pointers must point to initialized, aligned, contiguous storage valid for this call.
#[no_mangle]
pub unsafe extern "C" fn antcut_resolve_target_v1(
    text: *const u8,
    n: usize,
    clips: *const Clip,
    count: usize,
    ctx: Ctx,
) -> Out {
    if n > 8192
        || count > 131072
        || (n > 0 && text.is_null())
        || (count > 0
            && (clips.is_null() || !(clips as usize).is_multiple_of(std::mem::align_of::<Clip>())))
    {
        return err(BAD, 0, 0);
    }
    let s = if n == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(text, n)
    };
    let v = if count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(clips, count)
    };
    std::str::from_utf8(s)
        .map(|txt| resolve(txt, v, ctx))
        .unwrap_or_else(|_| err(BAD, 0, 0))
}
#[cfg(test)]
mod tests {
    use super::*;
    fn row(i: i64, l: u32, f: u32) -> Clip {
        Clip {
            start_ms: i * 2000,
            end_ms: (i + 1) * 2000,
            kind: l,
            flags: f,
        }
    }
    fn base() -> Vec<Clip> {
        vec![row(2, 1, 0), row(0, 1, 1), row(3, 1, 0), row(1, 1, 0)]
    }
    fn ctx() -> Ctx {
        Ctx {
            playhead_ms: 50,
            ..Ctx::default()
        }
    }
    fn check(q: &str, c: &[Clip], ctx: Ctx, tag: i32, id: i32) {
        let o = resolve(q, c, ctx);
        assert_eq!((o.tag, o.index), (tag, id), "{q}");
    }
    #[test]
    fn semantics() {
        let c = base();
        for (q, t, i) in [
            ("删除第3个视频", OK, 0),
            ("删除第 2 段视频", OK, 3),
            ("把倒数第二段音频静音", OOB, -1),
            ("把倒数第二段视频静音", OK, 0),
            ("下一段视频静音", OK, 3),
            ("上一段视频静音", OOB, -1),
            ("删除第零个视频", OOB, -1),
            ("第二段视频保留最后1秒", OK, 3),
            ("在第1秒分割选中的视频", OK, 1),
            ("选定的第二段静音", AMBIG, -1),
        ] {
            check(q, &c, ctx(), t, i)
        }
    }
    #[test]
    fn video_clip_alias_is_not_partial_deletion() {
        check("删除选中的视频片段", &base(), ctx(), OK, 1);
        check("移除选中的视频片段", &base(), ctx(), OK, 1);
        check("删除第2个视频片段", &base(), ctx(), OK, 3);
        for q in [
            "删除选中的视频片段原声",
            "删除第2个视频片段开头1秒",
            "删除第2个视频片段和第3个视频",
            "怎么删除选中的视频片段？",
            "不要删除选中的视频片段",
        ] {
            let result = resolve(q, &base(), ctx());
            assert_ne!(result.tag, OK, "{q}");
            assert_eq!(result.index, -1, "{q}");
        }
    }
    #[test]
    fn source_and_range() {
        let mut c = base();
        c[0].flags |= 4;
        check("该素材静音", &c, Ctx { flags: 1, ..ctx() }, OK, 0);
        check("该素材静音", &c, ctx(), MISSING, -1);
        c[3].flags |= 4;
        check("该素材静音", &c, Ctx { flags: 1, ..ctx() }, AMBIG, -1);
        check(
            "选区内的视频静音",
            &c,
            Ctx {
                flags: 4,
                mark_start_ms: 4000,
                mark_end_ms: 6000,
                ..ctx()
            },
            OK,
            0,
        );
        check(
            "选区内的视频静音",
            &c,
            Ctx {
                flags: 4,
                mark_start_ms: 4100,
                mark_end_ms: 5900,
                ..ctx()
            },
            MISSING,
            -1,
        );
        check(
            "选区内的视频静音",
            &c,
            Ctx {
                flags: 4,
                mark_start_ms: 5100,
                mark_end_ms: 500,
                ..ctx()
            },
            BAD,
            -1,
        );
    }
    #[test]
    fn project_management_is_not_clip_deletion() {
        for q in ["把当前项目移至最近删除", "从最近删除恢复冬日"] {
            check(q, &base(), ctx(), PROJECT_MANAGER, -1);
        }
        assert_ne!(
            resolve("把当前项目移至最近删除，然后删除第三个视频", &base(), ctx()).tag,
            OK
        );
    }
    #[test]
    fn lanes() {
        let mut c = base();
        c.extend([row(1, 2, 0), row(0, 2, 0), row(0, 3, 0), row(0, 4, 0)]);
        for (q, i) in [
            ("把第二个音频静音", 4),
            ("删除第一个音轨", 5),
            ("删除第一条字幕", 6),
            ("删除第一条配音", 7),
            ("把第3段视频的原声静音", 0),
        ] {
            check(q, &c, ctx(), OK, i)
        }
        check("删除第1段视频音乐", &c, ctx(), UNKNOWN, -1);
    }
    #[test]
    fn ties_and_unavailable() {
        let mut c = base();
        c[0].flags = 2;
        check("删除第3个视频", &c, ctx(), DISABLED, -1);
        c[0].flags = 0;
        c[0].start_ms = c[3].start_ms;
        check("删除第2个视频", &c, ctx(), AMBIG, -1);
        c[3].flags = 1;
        check("删除选中视频", &c, ctx(), AMBIG, -1)
    }
    #[test]
    fn ambiguity_never_defaults() {
        let c = base();
        for q in [
            "删除第二个或第三个视频",
            "给名为落日的镜头静音",
            "把第一个和第二个视频静音",
            "删掉所有视频然后删除第三个",
            "把末尾的东西静音",
            "删除“第一段”视频",
            "删除第十三百个镜头",
            "删除第999999999999999999999999999个视频",
            "删除第2.5个视频",
        ] {
            assert_ne!(resolve(q, &c, ctx()).tag, OK, "{q}");
        }
        check("如何删除第三个视频？", &c, ctx(), NONEDIT, -1);
        check("先别删除第3个", &c, ctx(), NONEDIT, -1)
    }
    #[test]
    fn cold_and_stale() {
        let mut c = base();
        c[1].flags = 0;
        check("那一个静音", &c, ctx(), MISSING, -1);
        check("把选中的片段静音", &c, ctx(), MISSING, -1);
        check(
            "下一段视频静音",
            &c,
            Ctx {
                playhead_ms: -1,
                ..ctx()
            },
            MISSING,
            -1,
        );
        check("把当前视频静音", &c, Ctx { flags: 2, ..ctx() }, MISSING, -1);
        check("删除第三个视频", &c, Ctx { flags: 2, ..ctx() }, OK, 0)
    }
    #[test]
    fn malformed_ffi() {
        let ctx = ctx();
        for o in unsafe {
            [
                antcut_resolve_target_v1(std::ptr::null(), 1, std::ptr::null(), 0, ctx),
                antcut_resolve_target_v1([255u8].as_ptr(), 1, std::ptr::null(), 0, ctx),
                antcut_resolve_target_v1(std::ptr::null(), 0, std::ptr::null(), 1, ctx),
                antcut_resolve_target_v1(std::ptr::null(), 99999, std::ptr::null(), 0, ctx),
            ]
        } {
            assert_eq!(o.tag, BAD)
        }
        let c = [Clip {
            start_ms: 3,
            end_ms: 2,
            kind: 1,
            flags: 0,
        }];
        check("视频静音", &c, ctx, BAD, -1);
    }
    #[test]
    fn permutation_and_reverse() {
        let mut c: Vec<_> = (0..99).map(|i| row(i, 1, 0)).collect();
        for k in 0..99 {
            c.rotate_left(k);
            for n in [1, 2, 9, 11, 20, 55, 99] {
                let o = resolve(&format!("倒数第{n}个视频静音"), &c, ctx());
                assert_eq!(o.tag, OK);
                assert_eq!(c[o.index as usize].start_ms, (99 - n) * 2000);
            }
        }
    }
}
