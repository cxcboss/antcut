//! Is there a *new* same-lane overlap after a gap-closing command?
//! Half-open intervals; old overlaps are allowed to persist.
//! For each lane, sweep clips by old start; admit earlier clips whose old end <=
//! current old start. A Fenwick prefix maximum on their new starts detects the
//! intersection in the new timeline. O(n log n) time, O(n) scratch, no dependencies.
#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Row {
    pub group: u64,
    pub old: i64,
    pub new: i64,
    pub len: i64,
}
fn intersects_eligible(input: &[Row]) -> bool {
    let mut by_start = input.to_vec();
    by_start.sort_unstable_by_key(|r| (r.group, r.old));
    let mut begin = 0;
    while begin < by_start.len() {
        let group = by_start[begin].group;
        let n = by_start[begin..].partition_point(|r| r.group == group);
        let rows = &by_start[begin..begin + n];
        if n > 1 {
            let mut ends = rows.to_vec();
            ends.sort_unstable_by_key(|r| r.old + r.len);
            let mut keys: Vec<i64> = rows.iter().map(|r| r.new).collect();
            keys.sort_unstable();
            keys.dedup();
            let mut tree = vec![i64::MIN; keys.len() + 1];
            let mut at = 0;
            for r in rows {
                while at < n && ends[at].old + ends[at].len <= r.old {
                    let done = ends[at];
                    at += 1;
                    let mut i = 1 + keys.partition_point(|x| *x < done.new);
                    while i < tree.len() {
                        tree[i] = tree[i].max(done.new + done.len);
                        i += i & i.wrapping_neg();
                    }
                }
                let mut i = keys.partition_point(|x| *x < r.new + r.len);
                while i > 0 {
                    if tree[i] > r.new {
                        return true;
                    }
                    i -= i & i.wrapping_neg();
                }
            }
        }
        begin += n;
    }
    false
}
fn checked(rows: &[Row]) -> i32 {
    if rows.iter().any(|r| {
        r.len <= 0
            || r.old < 0
            || r.new < 0
            || r.old.checked_add(r.len).is_none()
            || r.new.checked_add(r.len).is_none()
    }) {
        return -1;
    }
    intersects_eligible(rows) as i32
}
/// Returns 1 for a new overlap, 0 for none, -1 for unsupported/malformed input.
/// # Safety
/// ptr must be an aligned borrowed array of length `len` (never retained).
#[no_mangle]
pub unsafe extern "C" fn antcut_new_overlap_v1(ptr: *const Row, len: usize) -> i32 {
    if len == 0 {
        return 0;
    }
    if ptr.is_null() || !ptr.is_aligned() || len > 1_000_000 {
        return -1;
    }
    std::panic::catch_unwind(|| checked(unsafe { std::slice::from_raw_parts(ptr, len) }))
        .unwrap_or(-1)
}
#[cfg(test)]
mod tests {
    use super::*;
    fn ref_impl(rows: &[Row]) -> bool {
        rows.iter().enumerate().any(|(i, a)| {
            rows[..i].iter().any(|b| {
                a.group == b.group
                    && a.new < b.new + b.len
                    && b.new < a.new + a.len
                    && (a.old >= b.old + b.len || b.old >= a.old + a.len)
            })
        })
    }
    #[test]
    fn differential() {
        let mut seed = 15251u64;
        let mut r = || {
            seed = seed
                .wrapping_mul(6364136223846793005)
                .wrapping_add(1442695040888963407);
            seed >> 33
        };
        for case in 0..12000 {
            let n = (r() % 80) as usize;
            let rows: Vec<Row> = (0..n)
                .map(|_| {
                    let old = (r() % 1200) as i64;
                    Row {
                        group: r() % 6,
                        old,
                        new: if case % 3 == 0 {
                            old
                        } else {
                            (r() % 1200) as i64
                        },
                        len: 1 + (r() % 100) as i64,
                    }
                })
                .collect();
            assert_eq!(checked(&rows), ref_impl(&rows) as i32);
        }
    }
    #[test]
    fn fallback_and_boundaries() {
        let aligned = [0u64; 5];
        let bad = aligned.as_ptr().cast::<u8>().wrapping_add(1).cast::<Row>();
        unsafe {
            assert_eq!(antcut_new_overlap_v1(bad, 1), -1);
            assert_eq!(
                antcut_new_overlap_v1(aligned.as_ptr().cast::<Row>(), 1_000_001),
                -1
            );
        }

        let a = Row {
            group: 0,
            old: 0,
            new: 0,
            len: 10,
        };
        assert_eq!(
            checked(&[
                a,
                Row {
                    old: 10,
                    new: 10,
                    ..a
                }
            ]),
            0
        );
        assert_eq!(
            checked(&[
                a,
                Row {
                    old: 10,
                    new: 9,
                    ..a
                }
            ]),
            1
        );
        assert_eq!(
            checked(&[
                a,
                Row {
                    old: 9,
                    new: 9,
                    ..a
                }
            ]),
            0
        );
        assert_eq!(
            checked(&[
                a,
                Row {
                    old: 10,
                    new: 9,
                    group: 1,
                    ..a
                }
            ]),
            0
        );
        for r in [
            Row { len: 0, ..a },
            Row { old: -1, ..a },
            Row { new: i64::MAX, ..a },
        ] {
            assert_eq!(checked(&[r]), -1);
        }
        unsafe {
            assert_eq!(antcut_new_overlap_v1(std::ptr::null(), 0), 0);
            assert_eq!(antcut_new_overlap_v1(std::ptr::null(), 1), -1);
        }
    }
}
