//! SIX M: `--watch <player>`: one bot that stands beside a player as a second player's game would, and says what
//! reaches it, so one game can test what every other game is sent.
//!
//! Every 10 s, one line per kind (players, people, vehicles) of what the server sent: how many, the number of
//! updates each, the time between two updates of one entity (shared clock: as its owner stamped them) and how old a
//! pose was when it arrived (the owner's game to here, through the server). Hits: with `--hit N` it shoots at the
//! player every `--hit-every` seconds, N times, `--damage` each (KIND_HIT through the server's PvP rule), and prints
//! the shared-clock time of each, to match against the game's "combat: hurt by player" lines. Hurts it takes
//! (the player shooting it) and the player's own shots it sees are printed with their age.
//!
//! Lines start with "watch:".

use std::collections::BTreeMap;
use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use vimp_proto::client::Client;
use vimp_proto::{appearance, blob, health, shot, weapon, Pose, ENTITY_PED, ENTITY_PLAYER, ENTITY_VEHICLE, EVENT_SHOOT, NODE_APPEARANCE, NODE_HEALTH, NODE_IDENTITY, NODE_WEAPON};

pub struct Watch {
    pub server: SocketAddr,
    pub name: String,
    pub target: String,
    pub seconds: u64,
    pub ped_model: u64,
    pub gun: u64,
    pub hits: u32,
    pub hit_every_s: f32,
    /// Stands this many metres north of them, facing them (`--near 1.2`); 0: 5.7 m off.
    pub near: f32,
    /// Circles them at this speed (m/s) while it is `near` (`--circle 1.2`).
    pub circle: f32,
    /// A gunfight (`--duel 1.6`): gun up at them, stepping left and right at this speed (0: standing), hurt by their hits,
    /// dead at no health and back 5 s later. None: no gun in hand.
    pub duel: Option<f32>,
    /// Fights them with fists: each hit starts the next of these moves (`--box 0x..,0x..`), the damage 250 ms on.
    pub moves: Vec<u32>,
    /// With `--box`: the held one's move of each (a grab is two moves), 0 for a blow.
    pub theirs: Vec<u32>,
    /// Breaks out of a hold this many ms after it began (0: never).
    pub free_ms: u64,
    pub damage: u16,
    /// Also say hello for shared people and traffic (as a game does).
    pub hellos: bool,
    /// Where to stand until the player is seen (the server sends only what is within its range of us).
    pub center: [f32; 3],
}

#[derive(Default)]
struct Kind {
    updates: u64,
    gaps: Vec<u32>,
    ages: Vec<i32>,
}

fn pct<T: Copy + Ord>(v: &mut [T], p: f32) -> Option<T> {
    if v.is_empty() {
        return None;
    }
    v.sort_unstable();
    Some(v[(((v.len() - 1) as f32) * p).round() as usize])
}

fn kind_name(k: u8) -> &'static str {
    match k {
        ENTITY_PLAYER => "players",
        ENTITY_PED => "people",
        ENTITY_VEHICLE => "vehicles",
        _ => "other",
    }
}

pub fn run(w: Watch) -> i32 {
    let sock = UdpSocket::bind("0.0.0.0:0").expect("socket");
    sock.set_nonblocking(true).expect("nonblocking");
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let say = |m: String| println!("watch: {:.1} s {m}", start.elapsed().as_secs_f32());
    let mut cl = Client::new(&w.name);
    cl.key = Some(format!("bot{}", w.name.bytes().map(|b| format!("{b:02x}")).collect::<String>()).chars().chain("0".repeat(16).chars()).take(64).collect());
    let mut buf = [0u8; 1500];
    let pump = |cl: &mut Client, buf: &mut [u8; 1500], now: u64| {
        while let Ok((n, _)) = sock.recv_from(buf) {
            cl.on_datagram(&buf[..n], now);
        }
        for d in cl.tick(now) {
            let _ = sock.send_to(&d, w.server);
        }
    };
    let step = Duration::from_millis(10);

    let t0 = ms();
    while cl.id.is_none() {
        pump(&mut cl, &mut buf, ms());
        if let Some(r) = &cl.refused {
            say(format!("FAIL refused: {r}"));
            return 1;
        }
        if ms() - t0 > 15000 {
            say("FAIL no welcome in 15 s".into());
            return 1;
        }
        std::thread::sleep(step);
    }
    let me = cl.id.unwrap();
    say(format!("welcome, id {me}"));
    cl.set_node(me, NODE_APPEARANCE, appearance(w.ped_model, 0));
    cl.hello_vehicles();
    cl.send_blob(blob::KIND_HELLO_COMBAT, &[]);
    if w.hellos {
        cl.send_blob(blob::KIND_HELLO_NPCS, &[]);
        cl.send_blob(blob::KIND_HELLO_TRAFFIC, &[]);
    }

    let find = |cl: &Client| -> Option<(u16, Pose)> {
        cl.remotes.iter().find_map(|(&id, r)| {
            let n = r.nodes.get(&NODE_IDENTITY).map(|(_, d)| String::from_utf8_lossy(d).to_string())?;
            if n != w.target {
                return None;
            }
            let t = r.timeline.last_t()?;
            Some((id, r.timeline.at(t)?))
        })
    };
    let t0 = ms();
    let mut standing = Pose { pos: w.center, ..Pose::default() };
    let (pid, mut ppos) = loop {
        let now = ms();
        cl.send_move(me, standing, now);
        pump(&mut cl, &mut buf, now);
        if let Some((id, p)) = find(&cl) {
            break (id, p.pos);
        }
        if ms() - t0 > 60000 {
            let seen: Vec<String> = cl.remotes.iter().filter(|(_, r)| r.kind == ENTITY_PLAYER).map(|(id, r)| {
                let n = r.nodes.get(&NODE_IDENTITY).map(|(_, d)| String::from_utf8_lossy(d).to_string());
                format!("#{id} {n:?} pose {}", r.timeline.last_t().is_some())
            }).collect();
            say(format!("FAIL no player named {} in 60 s; players seen: {} (of {} entities)", w.target, seen.join(", "), cl.remotes.len()));
            return 1;
        }
        std::thread::sleep(step);
    };
    let place = |p: [f32; 3]| if w.near > 0.0 {
        Pose { pos: [p[0], p[1] + w.near, p[2]], heading: std::f32::consts::PI, ..Pose::default() }
    } else {
        Pose { pos: [p[0] + 4.0, p[1] + 4.0, p[2]], ..Pose::default() }
    };
    let mut blow_at = 0u64;
    let mut fighting = false;
    let mut free_at = 0u64;
    let (mut angle, mut blow_until, centre) = (0.0f32, 0u64, ppos);
    standing = place(ppos);
    say(format!("found {} (id {pid}) at {:.1},{:.1},{:.1}; standing 5.7 m off", w.target, ppos[0], ppos[1], ppos[2]));

    let mut last_t: BTreeMap<u16, u32> = BTreeMap::new();
    let mut kinds: BTreeMap<u8, Kind> = BTreeMap::new();
    let mut owners: BTreeMap<u64, u64> = BTreeMap::new();
    let mut report_at = ms() + 10000;
    let mut hits_sent = 0u32;
    let mut next_hit = ms() + 5000;
    let (mut hp, mut dead_at, mut gun_at, mut duel_x) = (200i16, 0u64, 0u64, 0.0f32);
    let mut duel_last = ms();
    if w.duel.is_some() {
        cl.set_node(me, NODE_HEALTH, health(hp, false));
    }
    let end = ms() + w.seconds * 1000;
    while ms() < end {
        let now = ms();
        cl.send_move(me, standing, now);
        pump(&mut cl, &mut buf, now);
        if w.circle > 0.0 && w.near > 0.0 {
            // Stands still while a blow plays, as a player does.
            if blow_until <= now { angle += w.circle / w.near * 0.01; }
            let (s, c) = angle.sin_cos();
            let v = if blow_until <= now { w.circle } else { 0.0 };
            standing.pos = [centre[0] + s * w.near, centre[1] + c * w.near, centre[2]];
            standing.vel = [c * v, -s * v, 0.0];
            // As a player: faces its way while it walks, them while it hits (measured 24-12: no sidestep with fists).
            standing.heading = if v > 0.0 { -std::f32::consts::FRAC_PI_2 - angle } else { std::f32::consts::PI - angle };
            standing.flags = if v > 0.0 { 1 /* walking */ } else { 0 };
        }
        if let Some(v) = w.duel {
            if dead_at > 0 && now - dead_at > 5000 {
                (hp, dead_at) = (200, 0);
                cl.set_node(me, NODE_HEALTH, health(hp, false));
                say("back alive".into());
            }
            let v = if dead_at > 0 { 0.0 } else if (now / 1500).is_multiple_of(2) { v } else { -v };
            duel_x += v * (now - duel_last) as f32 / 1000.0;
            duel_last = now;
            standing.pos = [centre[0] + duel_x, centre[1] + w.near, centre[2]];
            standing.vel = [v, 0.0, 0.0];
            standing.flags = if v != 0.0 { 1 } else { 0 };
            standing.heading = std::f32::consts::PI - (ppos[0] - standing.pos[0]).atan2(standing.pos[1] - ppos[1]);
            if now - gun_at >= 100 {
                gun_at = now;
                let mut g = weapon(w.gun, dead_at == 0);
                let wiggle = if (now / 100).is_multiple_of(2) { 0.0 } else { 0.001 };
                for x in [ppos[0], ppos[1], ppos[2] + 0.4 + wiggle] {
                    g.extend_from_slice(&x.to_le_bytes());
                }
                cl.set_node(me, NODE_WEAPON, g);
            }
        }
        let snow = cl.server_now(now);
        if let Some((_, p)) = find(&cl) {
            let d = ((p.pos[0] - standing.pos[0]).powi(2) + (p.pos[1] - standing.pos[1]).powi(2)).sqrt();
            if d > 40.0 {
                standing = place(p.pos);
                say(format!("{} moved off ({:.0} m): standing beside them again", w.target, d));
            }
            ppos = p.pos;
        }
        for (&id, r) in &cl.remotes {
            let Some(t) = r.timeline.last_t() else { continue };
            let prev = last_t.insert(id, t);
            if prev == Some(t) {
                continue;
            }
            let k = kinds.entry(r.kind).or_default();
            k.updates += 1;
            if let Some(p) = prev {
                k.gaps.push(t.wrapping_sub(p));
            }
            if let Some(s) = snow {
                k.ages.push(s.wrapping_sub(t) as i32);
            }
            *owners.entry((r.kind as u64) << 16 | r.owner as u64).or_default() += 1;
        }
        for (ent, t, kind, data) in std::mem::take(&mut cl.events) {
            if ent == pid && kind == vimp_proto::EVENT_MELEE {
                if let Some((ph, tgt, _, _, mv)) = vimp_proto::read_melee(&data) {
                    if w.free_ms > 0 && tgt == me && data.len() >= 31 {
                        if mv > 2 && free_at == 0 {
                            free_at = now + w.free_ms;
                        } else if free_at > 0 && now >= free_at {
                            free_at = 0;
                            say("breaks free".into());
                            cl.event(me, vimp_proto::EVENT_MELEE, vimp_proto::melee(2, pid, 0, [0.0; 3], 0), now);
                        }
                    }
                    let v = data.get(27..31).map_or(0, |b| u32::from_le_bytes(b.try_into().unwrap()));
                    say(format!("{} melee phase {ph} at #{tgt}{} move 0x{mv:08X} theirs 0x{v:08X}, {} ms old", w.target, if tgt == me { " (me)" } else { "" }, snow.map(|s| s.wrapping_sub(t) as i32).unwrap_or(-1)));
                }
            }
            if ent == pid && kind == EVENT_SHOOT {
                let age = snow.map(|s| s.wrapping_sub(t) as i32);
                say(format!("{}'s shot at s={t} seen here {} ms after it left their game (to {:?})", w.target,
                    age.unwrap_or(-1), vimp_proto::read_shot(&data)));
            }
        }
        for (kind, body) in std::mem::take(&mut cl.blobs) {
            if kind == blob::KIND_HURT {
                if let Some((from, dmg, weapon)) = blob::read_hurt(&body) {
                    say(format!("HURT by player {from}: {dmg} damage, weapon 0x{weapon:X}, at s={}", snow.unwrap_or(0)));
                    if w.duel.is_some() && dead_at == 0 {
                        hp = (hp - dmg as i16).max(0);
                        if hp == 0 {
                            dead_at = now;
                            say(format!("DEAD, s={}", snow.unwrap_or(0)));
                        }
                        cl.set_node(me, NODE_HEALTH, health(hp, hp == 0));
                    }
                }
            }
        }
        if !w.moves.is_empty() {
            if hits_sent < w.hits && now >= next_hit {
                let m = w.moves[hits_sent as usize % w.moves.len()];
                let mut d = vimp_proto::melee(1, pid, 0, match m {
                    1 => [0.0, 0.72, std::f32::consts::PI], // a hold between its moves: where they are to the holder
                    2 => [0.0, 0.25, 0.0],
                    _ => standing.pos,
                }, m);
                if let Some(v) = w.theirs.get(hits_sent as usize % w.moves.len()).filter(|v| **v != 0) {
                    d.extend_from_slice(&v.to_le_bytes());
                }
                cl.event(me, vimp_proto::EVENT_MELEE, d, now);
                fighting = true;
                hits_sent += 1;
                next_hit = now + (w.hit_every_s * 1000.0) as u64;
                blow_at = now + 250;
                blow_until = now + 1000;
                say(format!("BLOW {hits_sent}/{} move 0x{m:08X}, s={}", w.hits, snow.unwrap_or(0)));
            }
            if blow_at > 0 && now >= blow_at {
                blow_at = 0;
                cl.send_blob(blob::KIND_HIT, &blob::hit(pid, w.damage, w.gun));
            }
            if fighting && hits_sent >= w.hits && now >= next_hit {
                fighting = false;
                cl.event(me, vimp_proto::EVENT_MELEE, vimp_proto::melee(0, 0, 0, standing.pos, 0), now);
                say("stops fighting".into());
            }
        } else if w.hits > 0 && hits_sent < w.hits && now >= next_hit && dead_at == 0 {
            let aim = [ppos[0], ppos[1], ppos[2] + 0.5];
            cl.event(me, EVENT_SHOOT, shot(aim), now);
            cl.send_blob(blob::KIND_HIT, &blob::hit(pid, w.damage, w.gun));
            hits_sent += 1;
            next_hit = now + (w.hit_every_s * 1000.0) as u64;
            say(format!("HIT {hits_sent}/{} sent: {} damage at player {pid}, s={}", w.hits, w.damage, snow.unwrap_or(0)));
        }
        if now >= report_at {
            report_at = now + 10000;
            let live: BTreeMap<u8, usize> = cl.remotes.values().fold(BTreeMap::new(), |mut m, r| {
                if r.timeline.last_t().is_some() {
                    *m.entry(r.kind).or_default() += 1;
                }
                m
            });
            for (kind, k) in kinds.iter_mut() {
                let n = live.get(kind).copied().unwrap_or(0);
                let (g50, g95, gmax) = (pct(&mut k.gaps, 0.5), pct(&mut k.gaps, 0.95), k.gaps.iter().max().copied());
                let (a50, a95, amax) = (pct(&mut k.ages, 0.5), pct(&mut k.ages, 0.95), k.ages.iter().max().copied());
                say(format!("{}: {n} known, {} updates in 10 s; between updates p50 {:?} p95 {:?} max {:?} ms; pose age on arrival p50 {:?} p95 {:?} max {:?} ms",
                    kind_name(*kind), k.updates, g50, g95, gmax, a50, a95, amax));
                *k = Kind::default();
            }
            let by: Vec<String> = owners.iter().map(|(k, n)| format!("{} of #{}: {n}", kind_name((k >> 16) as u8), k & 0xFFFF)).collect();
            say(format!("updates by owner: {}", by.join(", ")));
            owners.clear();
        }
        std::thread::sleep(step);
    }
    let _ = sock.send_to(&cl.bye(), w.server);
    say("done: bye sent".into());
    0
}
