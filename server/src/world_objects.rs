//! S4: Broken and looted world objects persisted for late joiners (always on, negotiated with HELLO_OBJECTS).
//!
//! Players who announce `KIND_HELLO_OBJECTS` receive all currently tracked broken/looted objects on join,
//! and any new `KIND_OBJ_STATE` reported by a player (within reach and rate limit) is deduplicated by
//! `(model_hash, decimetre_pos)` and broadcast to all other capable players.

use std::collections::{BTreeMap, HashMap, VecDeque};

use crate::combat::Bucket;

/// Maximum broken/looted objects kept in memory (oldest evicted beyond this).
pub const MAX_OBJECTS: usize = 2048;
/// Maximum distance (m) from the reporting player to accept an object state change.
pub const OBJECT_REACH_M: f32 = 150.0;
/// Rate limit per player (objects/sec and burst).
pub const OBJECT_RATE: f64 = 8.0;
pub const OBJECT_BURST: f64 = 16.0;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ObjRecord {
    pub model: u32,
    pub pos: [f32; 3],
    pub state: u8,
    pub frag_idx: u8,
    pub flags: u16,
    pub at: u64,
}

type Key = (u32, i32, i32, i32);

fn quant_key(model: u32, pos: [f32; 3]) -> Key {
    (
        model,
        (pos[0] * 2.0).round() as i32,
        (pos[1] * 2.0).round() as i32,
        (pos[2] * 2.0).round() as i32,
    )
}

/// A loose object somebody knocked about (KIND_OBJ_MOVED), as last told.
#[derive(Debug, Clone)]
struct Moved {
    home: [f32; 3],
    by: u16,
    at: u64,
    wire: Vec<u8>,
}
/// Moves a second from one player (12 objects 10 times a second, and 16 pool balls 15 times), and how many are kept (the oldest go).
pub const MOVED_RATE: f64 = 380.0;
pub const MOVED_BURST: f64 = 760.0;
pub const MAX_MOVED: usize = 2048;
/// The one who moves an object moves it alone until it has not for this long.
pub const MOVED_HOLD_MS: u64 = 600;
/// How far one may lie from its place on the map, and how long it is kept lying there.
pub const MOVED_FAR_M: f32 = 300.0;
pub const MOVED_KEPT_MS: u64 = 30 * 60_000;

#[derive(Debug, Default)]
pub struct WorldObjects {
    moved: HashMap<u32, Vec<Moved>>,
    moved_limits: HashMap<u16, Bucket>,
    pub moved_ok: u64,
    pub moved_refused: u64,
    items: BTreeMap<Key, ObjRecord>,
    order: VecDeque<Key>,
    limits: HashMap<u16, Bucket>,
    pub accepted: u64,
    pub deduped: u64,
    pub refused: u64,
}

impl WorldObjects {
    /// Records an object state update from player `from` (at `player_pos`).
    /// Returns `Some(record)` if it is new or changed and should be broadcast to other players.
    #[allow(clippy::too_many_arguments)]
    pub fn report(
        &mut self,
        from: u16,
        player_pos: Option<[f32; 3]>,
        model: u32,
        pos: [f32; 3],
        state: u8,
        frag_idx: u8,
        flags: u16,
        now: u64,
    ) -> Option<ObjRecord> {
        if model == 0 || !pos.iter().all(|v| v.is_finite()) {
            self.refused += 1;
            return None;
        }
        if let Some(p) = player_pos {
            let d2 = (p[0] - pos[0]).powi(2) + (p[1] - pos[1]).powi(2) + (p[2] - pos[2]).powi(2);
            if d2 > OBJECT_REACH_M * OBJECT_REACH_M {
                self.refused += 1;
                return None;
            }
        }
        let b = self.limits.entry(from).or_insert_with(|| Bucket::new(OBJECT_BURST));
        if !b.take(now, OBJECT_RATE, OBJECT_BURST) {
            self.refused += 1;
            return None;
        }
        let key = quant_key(model, pos);
        if let Some(prev) = self.items.get_mut(&key) {
            let merged_state = prev.state | state;
            let merged_flags = prev.flags | flags;
            if merged_state == prev.state && merged_flags == prev.flags && prev.frag_idx == frag_idx {
                self.deduped += 1;
                return None;
            }
            prev.state = merged_state;
            prev.flags = merged_flags;
            prev.frag_idx = frag_idx;
            prev.at = now;
            self.accepted += 1;
            return Some(*prev);
        }
        let rec = ObjRecord { model, pos, state, frag_idx, flags, at: now };
        self.items.insert(key, rec);
        self.order.push_back(key);
        while self.items.len() > MAX_OBJECTS {
            if let Some(old) = self.order.pop_front() {
                self.items.remove(&old);
            } else {
                break;
            }
        }
        self.accepted += 1;
        Some(rec)
    }

    /// Player `from` says where a loose object is: true when the others are to hear it.
    pub fn moved(&mut self, from: u16, player_pos: Option<[f32; 3]>, body: &[u8], now: u64) -> bool {
        let ok = self.take_moved(from, player_pos, body, now);
        if ok {
            self.moved_ok += 1;
        } else {
            self.moved_refused += 1;
        }
        ok
    }

    fn take_moved(&mut self, from: u16, player_pos: Option<[f32; 3]>, body: &[u8], now: u64) -> bool {
        let Some((model, home, pos, _)) = vimp_proto::blob::read_obj_moved(body) else { return false };
        let d = |a: [f32; 3], b: [f32; 3]| ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) + (a[2] - b[2]).powi(2)).sqrt();
        if player_pos.is_none_or(|p| d(p, pos) > OBJECT_REACH_M) || d(home, pos) > MOVED_FAR_M {
            return false;
        }
        if !self.moved_limits.entry(from).or_insert_with(|| Bucket::new(MOVED_BURST)).take(now, MOVED_RATE, MOVED_BURST) {
            return false;
        }
        let of = self.moved.entry(model).or_default();
        if let Some(m) = of.iter_mut().find(|m| d(m.home, home) < 0.5) {
            if m.by != from && now.saturating_sub(m.at) < MOVED_HOLD_MS {
                return false;
            }
            (m.by, m.at, m.wire) = (from, now, body.to_vec());
            return true;
        }
        of.push(Moved { home, by: from, at: now, wire: body.to_vec() });
        if self.moved.values().map(Vec::len).sum::<usize>() > MAX_MOVED {
            if let Some((&k, i)) = self.moved.iter().filter_map(|(k, l)| l.iter().enumerate().min_by_key(|(_, m)| m.at).map(|(i, m)| (k, i, m.at))).min_by_key(|x| x.2).map(|(k, i, _)| (k, i)) {
                self.moved.get_mut(&k).unwrap().remove(i);
            }
        }
        true
    }

    /// Where every knocked over object lies, for one who joins.
    pub fn all_moved(&mut self, now: u64) -> Vec<Vec<u8>> {
        for l in self.moved.values_mut() {
            l.retain(|m| now.saturating_sub(m.at) < MOVED_KEPT_MS);
        }
        self.moved.values().flatten().map(|m| {
            let mut w = m.wire.clone();
            w[36] |= vimp_proto::blob::MOVED_REST;
            w
        }).collect()
    }

    pub fn all(&self) -> impl Iterator<Item = &ObjRecord> {
        self.items.values()
    }

    pub fn len(&self) -> usize {
        self.items.len()
    }

    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }

    pub fn forget(&mut self, player: u16) {
        self.limits.remove(&player);
        self.moved_limits.remove(&player);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use vimp_proto::blob::{OBJ_BROKEN, OBJ_LOOTED};

    #[test]
    fn one_moves_a_loose_object_at_a_time_and_it_is_kept() {
        use vimp_proto::blob::{obj_moved, read_obj_moved, MOVED_REST};
        let q = [0.0, 0.0, 0.0, 1.0];
        let at = |x: f32| obj_moved(7, [10.0, 0.0, 0.0], [x, 0.0, 0.0], q, 0);
        assert_eq!(read_obj_moved(&at(11.0)), Some((7, [10.0, 0.0, 0.0], [11.0, 0.0, 0.0], 0)));
        let mut w = WorldObjects::default();
        let near = Some([12.0, 0.0, 0.0]);
        assert!(w.moved(1, near, &at(11.0), 1000));
        assert!(!w.moved(2, near, &at(9.0), 1200), "another one's while it still moves");
        assert!(w.moved(1, near, &at(12.0), 1300));
        assert!(w.moved(2, near, &at(9.0), 2000), "later anybody's");
        assert!(!w.moved(2, Some([400.0, 0.0, 0.0]), &at(9.0), 2100), "from far away");
        assert!(!w.moved(2, None, &at(9.0), 2100) && !w.moved(2, near, &at(9.0)[..30], 2100));
        assert!(!w.moved(2, Some([900.0, 0.0, 0.0]), &at(900.0), 2100), "too far from its place");
        let all = w.all_moved(3000);
        assert_eq!((all.len(), all[0][36]), (1, MOVED_REST));
        assert!(w.all_moved(3000 + MOVED_KEPT_MS).is_empty());
        let many = (0..3000).filter(|i| w.moved(1, near, &obj_moved(8, [10.0, *i as f32 * 0.04, 0.0], [10.0, 0.0, 0.0], q, 0), 9000)).count();
        assert!(many <= MOVED_BURST as usize, "{many} at once");
    }

    #[test]
    fn dedup_reach_and_merge() {
        let mut w = WorldObjects::default();
        // Out of reach is refused.
        assert!(w.report(1, Some([0.0, 0.0, 0.0]), 0x1234, [500.0, 0.0, 0.0], OBJ_BROKEN, 0, 0, 100).is_none());
        assert_eq!(w.refused, 1);
        // Valid report accepted.
        let r1 = w.report(1, Some([10.0, 0.0, 0.0]), 0x1234, [12.1, 3.0, 1.0], OBJ_BROKEN, 0, 0, 100).unwrap();
        assert_eq!(r1.state, OBJ_BROKEN);
        // Same spot from another player deduplicated.
        assert!(w.report(2, Some([11.0, 0.0, 0.0]), 0x1234, [12.2, 3.0, 1.0], OBJ_BROKEN, 0, 0, 150).is_none());
        assert_eq!(w.deduped, 1);
        // Additional flag (looted) merges and broadcasts.
        let r2 = w.report(2, Some([11.0, 0.0, 0.0]), 0x1234, [12.1, 3.0, 1.0], OBJ_LOOTED, 0, 0, 200).unwrap();
        assert_eq!(r2.state, OBJ_BROKEN | OBJ_LOOTED);
        assert_eq!(w.len(), 1);
    }
}
