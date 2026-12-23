//! SIX M: `--crowd <player> [--cars N] [--people N] [--move] [--churn S] [--seconds N]`: a second player who stands near
//! the player and shares N cars and N people round them, as a friend's game does. What the copies cost a frame is then
//! read in the player's own log. `--move`: they drive and walk in rings; `--churn S`: each is given up after S seconds
//! and another comes in its place, as traffic does.
use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use vimp_proto::client::Client;
use vimp_proto::{appearance, blob, traffic_meta, Pose, ENTITY_PED, ENTITY_VEHICLE, NODE_APPEARANCE, NODE_IDENTITY, NODE_TRAFFIC};

pub struct Crowd {
    pub server: SocketAddr,
    pub target: String,
    pub cars: usize,
    pub people: usize,
    pub moving: bool,
    pub churn: f32,
    pub seconds: u64,
    pub name: String,
    pub car_models: Vec<u64>,
    pub ped_models: Vec<u64>,
}

struct One {
    local: u16,
    car: bool,
    of: usize,
    born: u64,
    told: bool,
    next: u64,
}

pub fn run(w: Crowd) -> i32 {
    let sock = UdpSocket::bind("0.0.0.0:0").expect("socket");
    sock.set_nonblocking(true).expect("nonblocking");
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let mut cl = Client::new(&w.name);
    cl.key = Some(w.name.bytes().map(|b| format!("{b:02x}")).chain(std::iter::repeat_n("0".into(), 64)).collect::<String>()[..64].into());
    let mut buf = [0u8; 1500];
    let (mut said, mut center): (bool, Option<[f32; 3]>) = (false, None);
    let mut all: Vec<One> = Vec::new();
    let (mut next_local, mut next_say, mut made) = (0x3000u16, 5000u64, 0u32);
    while ms() < w.seconds * 1000 {
        let now = ms();
        while let Ok((n, _)) = sock.recv_from(&mut buf) {
            cl.on_datagram(&buf[..n], now);
        }
        for d in cl.tick(now) {
            let _ = sock.send_to(&d, w.server);
        }
        if let Some(r) = &cl.refused {
            println!("crowd: FAIL refused: {r}");
            return 1;
        }
        std::thread::sleep(Duration::from_millis(5));
        let Some(me) = cl.id else { continue };
        if !said {
            said = true;
            cl.set_node(me, NODE_APPEARANCE, appearance(w.ped_models[0], 0));
            cl.hello_vehicles();
            cl.send_blob(blob::KIND_HELLO_NPCS, &[]);
            cl.send_blob(blob::KIND_HELLO_TRAFFIC, &[]);
        }
        if center.is_none() {
            center = cl
                .remotes
                .values()
                .find(|r| r.nodes.get(&NODE_IDENTITY).is_some_and(|(_, d)| d == w.target.as_bytes()))
                .and_then(|r| r.timeline.last_t().and_then(|t| r.timeline.at(t)))
                .map(|p| p.pos);
            if let Some(c) = center {
                println!("crowd: {} is at {c:.1?}", w.target);
            } else {
                cl.send_move(me, Pose { pos: [-2847.0, 830.0, 3.8], ..Pose::default() }, now);
                continue;
            }
        }
        let c = center.unwrap();
        cl.send_move(me, Pose { pos: [c[0] + 2.0, c[1] + 6.0, c[2]], ..Pose::default() }, now);
        if !cl.vehicles {
            continue;
        }
        // Up to 6 new ones a tick of ours, so the server's own flood limit is not what we measure.
        let mut fresh = 0;
        for car in [true, false] {
            let want = if car { w.cars } else { w.people };
            for of in 0..want {
                if fresh >= 6 || all.iter().any(|o| o.car == car && o.of == of) {
                    continue;
                }
                cl.claim(next_local, if car { ENTITY_VEHICLE } else { ENTITY_PED });
                // Lives of different lengths, so they do not all change in one frame.
                all.push(One { local: next_local, car, of, born: now + (of as u64 * 977) % 4000, told: false, next: now });
                next_local = if next_local > 0xE000 { 0x3000 } else { next_local + 1 };
                fresh += 1;
                made += 1;
            }
        }
        for o in &mut all {
            let Some(&net) = cl.mine.get(&o.local) else { continue };
            if !o.told {
                o.told = true;
                let m = if o.car { &w.car_models } else { &w.ped_models };
                cl.set_node(net, NODE_APPEARANCE, appearance(m[o.of % m.len()], o.of as u64));
                if o.car {
                    cl.set_node(net, NODE_TRAFFIC, traffic_meta(if w.moving { 1 } else { 2 }, 0));
                }
            }
            if now < o.next {
                continue;
            }
            o.next = now + if w.moving { 66 } else { 500 };
            // Rings: people 24, 36, 48... m out, cars 24, 31, 38... m out, spaced so none touch.
            let (per, r0, step, speed) = if o.car { (18, 24.0f32, 7.0f32, 7.0f32) } else { (7, 24.0, 12.0, 1.4) };
            let (ring, k) = (o.of / per, o.of % per);
            let r = r0 + step * ring as f32;
            let turn = std::f32::consts::TAU * k as f32 / per as f32 + if w.moving { speed * now as f32 / 1000.0 / r } else { 0.0 };
            let v = if w.moving { speed } else { 0.0 };
            let pos = [c[0] + r * turn.cos(), c[1] + r * turn.sin(), c[2]];
            let vel = [-v * turn.sin(), v * turn.cos(), 0.0];
            let p = Pose { pos, heading: (turn + std::f32::consts::PI).rem_euclid(std::f32::consts::TAU) - std::f32::consts::PI, vel, ..Pose::default() };
            if o.car {
                cl.send_vehicle_move(net, p, now);
            } else {
                cl.send_move(net, p, now);
            }
        }
        if w.churn > 0.0 {
            let life = (w.churn * 1000.0) as u64;
            let old: Vec<u16> = all.iter().filter(|o| now > o.born + life).map(|o| o.local).collect();
            for l in old {
                cl.release(l);
                all.retain(|o| o.local != l);
            }
        }
        if now >= next_say {
            next_say = now + 5000;
            println!("crowd: {:.0} s: {} shared of {} ({} made in all)", now as f32 / 1000.0, all.iter().filter(|o| o.told).count(), all.len(), made);
        }
    }
    let _ = sock.send_to(&cl.bye(), w.server);
    0
}
