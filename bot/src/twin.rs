//! SIX M: `--twin <player>`: a second player whose game made the same world. Everything the player's game shares as
//! traffic or parked, this one shares too, on the same spots, as two games on one map do (that is what put two cars in
//! every space). It keeps the rule of client/oneworld.h: of two on one spot the lower id's stays. Join before the
//! player to have the lower id (their game must give way), after them to have the higher (it must not).
//!
//! Every 5 s: spots with two cars on them (doubles), cars seen, cars of ours that stay, driven cars and the time
//! between their updates. At the end: PASS when no doubles are left. With `--leave N`, after N seconds it walks 400 m
//! off and hands its cars over; then it says who has them.
use std::collections::BTreeMap;
use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use vimp_proto::client::Client;
use vimp_proto::{appearance, blob, traffic_meta, Pose, ENTITY_VEHICLE, NODE_APPEARANCE, NODE_IDENTITY, NODE_TRAFFIC};

pub struct Twin {
    pub server: SocketAddr,
    pub target: String,
    pub seconds: u64,
    pub leave: u64,
    pub center: [f32; 3],
    pub model: u64,
    pub name: String,
    /// Cars of our own from the start, in a ring round `center`: two bots then test the server with no game.
    pub seed: u32,
    /// After this many seconds: a car of ours burns, one has burst tyres, one blows up (their copies must follow), and
    /// the same is told of three of theirs (KIND_CAR_HIT: their game must do it and say so).
    pub hurt: u64,
    /// After this many seconds: we drive into the parked car nearest the player (KIND_PUSH) and push it 5 m east in 1.5 s.
    pub ram: u64,
    /// Where we stand from the player.
    pub offset: [f32; 2],
}

struct Own {
    pose: Pose,
    of: u16,
    meta: bool,
}

/// NODE_VEHSTATE of parts and flags (1 blown up, 2 on fire).
fn state(s: &[u8; 7]) -> Vec<u8> {
    let mut d = s[..6].to_vec();
    d.extend_from_slice(&[0, 0, 0, 0, 0]);
    d.extend_from_slice(&[64 | (s[6] & 1), 0, s[6] & 2]); // body known, dirt, on fire
    d
}

fn near(a: [f32; 3], b: [f32; 3], m: f32) -> bool {
    (a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) <= m * m && (a[2] - b[2]).abs() <= 2.0
}

pub fn run(w: Twin) -> i32 {
    let sock = UdpSocket::bind("0.0.0.0:0").expect("socket");
    sock.set_nonblocking(true).expect("nonblocking");
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let say = |m: String| println!("twin: {:.1} s {m}", start.elapsed().as_secs_f32());
    let mut cl = Client::new(&w.name);
    cl.key = Some(w.name.bytes().map(|b| format!("{b:02x}")).chain(std::iter::repeat_n("0".into(), 64)).collect::<String>()[..64].into());
    let mut buf = [0u8; 1500];
    let mut stand = Pose { pos: w.center, ..Pose::default() };
    let (mut said, mut asked) = (false, false);
    let mut own: BTreeMap<u16, Own> = BTreeMap::new(); // by our number
    let mut done: BTreeMap<u16, u64> = BTreeMap::new(); // theirs already copied
    let mut last: BTreeMap<u16, u32> = BTreeMap::new();
    let mut gaps: Vec<u32> = Vec::new();
    let (mut next_scan, mut next_say, mut next_local) = (0u64, 5000u64, 0x3000u16);
    let (mut made, mut ours_gave, mut left, mut doubles, mut best) = (0u32, 0u32, false, 0usize, 0usize);
    let mut handed: Vec<u16> = Vec::new();
    let mut hit: Vec<(u16, [u8; 7])> = Vec::new();
    let mut hurt_done = false;
    let mut seeded: BTreeMap<u16, [f32; 3]> = BTreeMap::new(); // --seed: our cars, where they stood
    let mut ram: Option<(u16, Pose, Option<u64>)> = None; // --ram: the car, where it stood, and when it became ours
    let mut looks: BTreeMap<u16, [u8; 7]> = BTreeMap::new();
    let mut changed: Vec<u16> = Vec::new();
    while ms() < w.seconds * 1000 {
        let now = ms();
        while let Ok((n, _)) = sock.recv_from(&mut buf) {
            cl.on_datagram(&buf[..n], now);
        }
        for d in cl.tick(now) {
            let _ = sock.send_to(&d, w.server);
        }
        if let Some(r) = &cl.refused {
            say(format!("FAIL refused: {r}"));
            return 1;
        }
        std::thread::sleep(Duration::from_millis(10));
        let Some(me) = cl.id else { continue };
        if !said {
            said = true;
            say(format!("welcome, id {me}"));
            cl.set_node(me, NODE_APPEARANCE, appearance(w.model, 0));
            cl.hello_vehicles();
            cl.send_blob(blob::KIND_HELLO_NPCS, &[]);
            cl.send_blob(blob::KIND_HELLO_TRAFFIC, &[]);
        }
        cl.send_move(me, stand, now);
        if own.is_empty() && next_local == 0x3000 && w.seed > 0 && cl.vehicles {
            for i in 0..w.seed {
                let mut p = Pose { pos: w.center, ..Pose::default() };
                // round `center`, far enough from each other for one to blow up alone
                let turn = std::f32::consts::TAU * i as f32 / w.seed as f32;
                p.pos[0] += 15.0 * turn.cos();
                p.pos[1] += 15.0 * turn.sin();
                done.insert(i as u16, 0xAB8A_9425_D879_B1C4);
                cl.claim(next_local, ENTITY_VEHICLE);
                own.insert(next_local, Own { pose: p, of: i as u16, meta: false });
                next_local += 1;
                made += 1;
            }
        }
        // Cars handed to us: we go on with them where they are, as a game does.
        let given: Vec<(u16, Pose)> = cl
            .driving
            .keys()
            .filter(|&&n| !cl.mine.values().any(|m| *m == n))
            .filter_map(|&n| cl.remotes.get(&n).and_then(|r| r.timeline.last_t().and_then(|t| r.timeline.at(t))).map(|p| (n, p)))
            .collect();
        if now >= next_scan {
            for (n, p) in given.iter().filter(|g| ram.as_ref().is_none_or(|r| r.0 != g.0)) {
                cl.send_vehicle_move(*n, *p, now);
            }
        }
        if w.seed > 0 && seeded.len() < own.len() {
            seeded = own.iter().filter_map(|(l, o)| Some((*cl.mine.get(l)?, o.pose.pos))).collect();
        }
        if let Some((net, from, since)) = &mut ram {
            if since.is_none() {
                *since = cl.driving.contains_key(net).then_some(now);
                if since.is_some() {
                    say(format!("car {net} is ours: pushing it"));
                }
            }
            if let Some(t0) = since {
                let t = ((now - *t0) as f32 / 1500.0).min(1.0);
                let mut p = *from;
                p.pos[0] += 5.0 * t;
                p.vel = [if t < 1.0 { 3.33 } else { 0.0 }, 0.0, 0.0];
                if now % 100 < 11 {
                    cl.send_vehicle_move(*net, p, now);
                }
            }
        }
        // What the player's game did to our cars: taken as a game takes it, and said to everyone.
        for (kind, body) in &cl.blobs {
            let Some((net, by, s)) = (*kind == blob::KIND_CAR_HURT).then(|| blob::read_car_hurt(body)).flatten() else { continue };
            let st = looks.entry(net).or_insert([0, 0, 0, 0, 250, 250, 0]);
            for i in 0..4 {
                st[i] |= s[i];
            }
            st[4] = st[4].min(s[4]);
            st[5] = st[5].min(s[5]);
            st[6] |= s[6];
            say(format!("our car {net} was hit by {by}: {s:?}, now {st:?}"));
            changed.push(net);
        }
        for net in changed.drain(..) {
            cl.set_node(net, vimp_proto::NODE_VEHSTATE, state(&looks[&net]));
        }
        cl.blobs.clear();
        cl.events.clear();
        for (&id, r) in &cl.remotes {
            if r.nodes.get(&NODE_TRAFFIC).and_then(|(_, d)| d.first()) != Some(&1) {
                continue;
            }
            let Some(t) = r.timeline.last_t() else { continue };
            if let Some(p) = last.insert(id, t) {
                if p != t {
                    gaps.push(t.wrapping_sub(p));
                }
            }
        }
        if now < next_scan {
            continue;
        }
        next_scan = now + 500;
        let target = cl.remotes.iter().find_map(|(&id, r)| {
            let n = r.nodes.get(&NODE_IDENTITY).map(|(_, d)| String::from_utf8_lossy(d).to_string())?;
            (n == w.target).then(|| r.timeline.last_t().and_then(|t| r.timeline.at(t)).map(|p| (id, p.pos)))?
        });
        let Some((pid, ppos)) = target else { continue };
        if !asked {
            asked = true;
            say(format!("found {} (id {pid}): {} id is lower", w.target, if me < pid { "our" } else { "their" }));
        }
        if !left && w.seed == 0 {
            stand.pos = [ppos[0] + w.offset[0], ppos[1] + w.offset[1], ppos[2]];
        }
        // Theirs, standing: what our game would have made there too.
        let theirs: Vec<(u16, u64, Pose, u8)> = cl
            .remotes
            .iter()
            .filter(|(_, r)| r.kind == ENTITY_VEHICLE && r.owner == pid)
            .filter_map(|(&id, r)| {
                let kind = *r.nodes.get(&NODE_TRAFFIC)?.1.first()?;
                let model = u64::from_le_bytes(r.nodes.get(&NODE_APPEARANCE)?.1.get(..8)?.try_into().ok()?);
                Some((id, model, r.timeline.last_t().and_then(|t| r.timeline.at(t))?, kind))
            })
            .collect();
        if !left && now > 3000 {
            for (id, model, pose, kind) in &theirs {
                if w.seed > 0 || *kind != 2 || own.len() >= 100 || done.contains_key(id) {
                    continue;
                }
                done.insert(*id, *model);
                let mut p = *pose;
                p.pos[0] += 0.1;
                cl.claim(next_local, ENTITY_VEHICLE);
                own.insert(next_local, Own { pose: p, of: *id, meta: false });
                next_local += 1;
                made += 1;
            }
        }
        // The rule: theirs stays when their id is lower.
        let gone: Vec<u16> = own
            .iter()
            .filter(|(_, o)| pid < me && o.meta && theirs.iter().any(|t| near(t.2.pos, o.pose.pos, 1.6)))
            .map(|(&l, _)| l)
            .collect();
        for l in gone {
            cl.release(l);
            own.remove(&l);
            ours_gave += 1;
        }
        for (l, o) in own.iter_mut() {
            let Some(&net) = cl.mine.get(l) else { continue };
            if !o.meta {
                o.meta = true;
                let model = done[&o.of];
                cl.set_node(net, NODE_APPEARANCE, appearance(model, 0));
                cl.set_node(net, NODE_TRAFFIC, traffic_meta(2, 0));
            }
            cl.send_move(net, o.pose, now);
        }
        if w.leave > 0 && !left && now > w.leave * 1000 {
            left = true;
            stand.pos[0] += 400.0;
            for l in own.keys() {
                if let Some(&net) = cl.mine.get(l) {
                    cl.send_blob(blob::KIND_TRAFFIC_RELEASE, &blob::npc_release(net));
                    handed.push(net);
                }
            }
            own.clear();
            say(format!("walked 400 m off and handed over {} cars", handed.len()));
        }
        if w.hurt > 0 && !hurt_done && now > w.hurt * 1000 {
            hurt_done = true;
            // parts, then flags (1 blown up, 2 on fire)
            let ways: [[u8; 7]; 5] = [
                [0, 0, 0, 0, 200, 60, 2],
                [0, 0, 3, 0, 150, 250, 0],
                [0, 0, 0, 0, 0, 0, 1],
                [0, 0, 0, 0, 150, 175, 0], // a tired engine, not on fire
                [0, 3, 0, 0, 200, 240, 0], // two of its second byte's parts gone
            ];
            let close = |p: &Pose| (p.pos[0] - ppos[0]).hypot(p.pos[1] - ppos[1]);
            let mut mine: Vec<(f32, u16)> = own.iter().filter_map(|(l, o)| Some((close(&o.pose), *cl.mine.get(l)?))).collect();
            let mut their: Vec<(f32, u16)> = theirs.iter().filter(|t| t.3 == 2).map(|t| (close(&t.2), t.0)).collect();
            if w.seed == 0 {
                mine.sort_by(|a, b| a.0.total_cmp(&b.0));
                mine.retain(|c| c.0 > 9.0);
            }
            their.sort_by(|a, b| a.0.total_cmp(&b.0));
            for (s, (m, net)) in ways.iter().zip(mine.iter()) {
                looks.insert(*net, *s);
                cl.set_node(*net, vimp_proto::NODE_VEHSTATE, state(s));
                say(format!("our car {net}, {m:.0} m from them: now {s:?}"));
            }
            for (s, (m, net)) in ways.iter().zip(their.iter().filter(|c| c.0 > 9.0)) {
                cl.send_blob(blob::KIND_CAR_HIT, &blob::car_hit(*net, *s));
                hit.push((*net, *s));
                say(format!("their car {net}, {m:.0} m from them: told {s:?}"));
            }
        }
        if w.ram > 0 && ram.is_none() && now > w.ram * 1000 {
            let sat = |n: u16| cl.seats.contains_key(&(n, -1));
            let mut near: Vec<(f32, u16, Pose)> = cl.remotes.iter().filter(|(&n, r)| r.kind == ENTITY_VEHICLE && r.owner == pid && !sat(n)).filter_map(|(&n, r)| Some((r.timeline.last_t().and_then(|t| r.timeline.at(t))?, n))).map(|(p, n)| ((p.pos[0] - ppos[0]).hypot(p.pos[1] - ppos[1]), n, p)).collect();
            near.sort_by(|a, b| a.0.total_cmp(&b.0));
            if let Some((m, net, at)) = near.first() {
                cl.send_blob(blob::KIND_PUSH, &blob::push(*net));
                say(format!("asked for car {net}, {m:.1} m from them, to push it"));
                ram = Some((*net, *at, None));
            }
        }
        doubles = own.values().filter(|o| o.meta && theirs.iter().any(|t| near(t.2.pos, o.pose.pos, 1.6))).count();
        best = best.max(doubles);
        if now >= next_say {
            // vehicles of theirs lying over, and two of theirs on one spot: a pile-up the count of doubles does not see
            let tipped: Vec<String> = theirs.iter().filter(|t| t.2.rot[0].abs() > 0.26 || t.2.rot[1].abs() > 0.26)
                .map(|t| format!("{} at {:.1},{:.1},{:.1} tilt {:.2}/{:.2} rad", t.0, t.2.pos[0], t.2.pos[1], t.2.pos[2], t.2.rot[0], t.2.rot[1])).collect();
            let mut pairs = Vec::new();
            for (i, a) in theirs.iter().enumerate() {
                for b in &theirs[i + 1..] {
                    if near(a.2.pos, b.2.pos, 1.8) { pairs.push(format!("{}+{} at {:.1},{:.1}", a.0, b.0, a.2.pos[0], a.2.pos[1])); }
                }
            }
            say(format!("tipped {}: {} | on one spot {}: {}", tipped.len(), tipped.join("; "), pairs.len(), pairs.join("; ")));
        }
        if now >= next_say {
            next_say = now + 5000;
            gaps.sort_unstable();
            let g = |p: f32| gaps.get(((gaps.len().max(1) - 1) as f32 * p) as usize).copied().unwrap_or(0);
            say(format!(
                "doubles {doubles} (most {best}); theirs {} ({} driven, updates {} ms apart, p95 {} ms), ours {} of {made} made, {ours_gave} gave way",
                theirs.len(),
                theirs.iter().filter(|t| t.3 == 1).count(),
                g(0.5),
                g(0.95),
                own.len()
            ));
            gaps.clear();
            let states = theirs.iter().filter(|t| cl.remotes.get(&t.0).is_some_and(|r| r.nodes.contains_key(&vimp_proto::NODE_VEHSTATE))).count();
            say(format!("their cars whose look and damage we know: {states} of {}", theirs.len()));
            for (net, at) in &seeded {
                let by = cl.owners.get(net).map_or(me, |o| o.0);
                let p = cl.remotes.get(net).and_then(|r| r.timeline.last_t().and_then(|t| r.timeline.at(t)));
                if let (true, Some(p)) = (by != me, p) {
                    say(format!("our car {net} is player {by}'s now: we see it at {:.2},{:.2}, {:.2} m from where it stood", p.pos[0], p.pos[1], (p.pos[0] - at[0]).hypot(p.pos[1] - at[1])));
                }
            }
            for (net, s) in &hit {
                let d = cl.remotes.get(net).and_then(|r| r.nodes.get(&vimp_proto::NODE_VEHSTATE)).map(|(_, d)| d.clone());
                say(format!("their car {net}, told {s:?}: they say {d:?}"));
            }
            if left {
                let by = handed.iter().filter_map(|n| cl.owners.get(n)).fold(BTreeMap::new(), |mut m, o| {
                    *m.entry(o.0).or_insert(0) += 1;
                    m
                });
                say(format!("cars we handed over, by who has them now: {by:?}"));
            }
        }
    }
    let _ = sock.send_to(&cl.bye(), w.server);
    let ok = made > 0 && doubles == 0;
    say(format!("{}: {doubles} doubles left of {made} cars made twice", if ok { "PASS" } else { "FAIL" }));
    i32::from(!ok)
}
