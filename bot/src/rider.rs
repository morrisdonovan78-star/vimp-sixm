//! `--ride <player> --car-model 0x.. [--name rider] [--off 0,-1.7,1.9] [--walk] [--seconds 60]`: a player who stands on a
//! vehicle (NODE_STAND), for tests with one game: does the game keep its copy in the truck's bed while it drives?
//!
//! It joins, waits for the player, takes the vehicle of that model nearest to them and stands on it at `--off` (metres
//! in the vehicle's axes), as a real game would: its own pose is where the vehicle was `LATE` ms ago (it draws other
//! players' vehicles that late) and the node says the place on it. With `--walk` it walks up and down 1 m either way.

use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use vimp_proto::blob;
use vimp_proto::client::Client;
use vimp_proto::{
    appearance, read_appearance, vehicle, Pose, ENTITY_VEHICLE, EVENT_ENTER_VEHICLE, EVENT_LEAVE_VEHICLE, F_VEHICLE, NODE_APPEARANCE,
    NODE_IDENTITY, NODE_VEHICLE,
};

pub const NODE_STAND: u8 = 26;
const NODE_ACTIVITY: u8 = 14;
const NODE_FIRES: u8 = 27;
const NODE_CUE: u8 = 28;
const LATE: u32 = 100;

pub struct Rider {
    pub server: SocketAddr,
    pub target: String,
    pub name: String,
    pub car_model: u64,
    pub ped_model: u64,
    pub off: [f32; 3],
    pub walk: bool,
    /// Looks at the phone the first `phone` seconds.
    pub phone: u64,
    /// Three fires burn 6 m west of the player the first `fires` seconds.
    pub fires: u64,
    /// Throws a molotov 6 m west of the player after 5 s, as a game tells it: the explosion, then one fire for 8 s.
    pub molotov: bool,
    /// Is on fire from the 4th to the `burn`th second.
    pub burn: u64,
    /// Knocks a loose object over after 6 s: its model, its place on the map, how far (x, y); it flies 1.5 s.
    /// Joins every race it is asked to and goes straight for the finish, m/s (0: does not).
    pub racer: f32,
    pub loose: Option<(u32, [f32; 3], [f32; 2])>,
    /// Tells after 3 s where all of these lie, at once: model, home, place (a server full of knocked over things).
    pub lying: Vec<(u32, [f32; 3], [f32; 3])>,
    /// Doors: model, place, and how far each is swung: at 6 s, and back to 0 at 12 s.
    pub doors: Vec<(u32, [f32; 4])>,
    /// Breaks these objects at 6 s: model and place.
    pub breaks: Vec<(u32, [f32; 4])>,
    /// Plays a break after 6 s: every ball of this file (`model x y z`, its place in the rack) rolls 3 s, 15 times a second.
    pub balls: Vec<(u32, [f32; 3])>,
    /// Plays pool at this spot (x, y, z, heading), the cue in hand: stands 4 s, leans in 3 s, draws back 1.5 s, strikes, again.
    pub pool: Option<[f32; 4]>,
    /// Shares cutscenes: what sixm-share would be told goes into this file (sharetest.exe reads it).
    pub scenes: String,
    /// Its own cutscene, seconds from and to.
    pub scene: (u64, u64),
    pub seconds: u64,
    /// Sits in the passenger seat from the one to the other second after it found the vehicle (`--seat 4-20`); beside it else.
    pub seat: Option<(u64, u64)>,
}

pub fn stand_node(net: u16, t: u32, off: [f32; 3], heading: f32) -> Vec<u8> {
    let mut d = net.to_le_bytes().to_vec();
    if net == 0 {
        return d;
    }
    d.extend_from_slice(&t.to_le_bytes());
    for v in off {
        d.extend_from_slice(&((v * 256.0).round() as i16).to_le_bytes());
    }
    d.extend_from_slice(&((heading.rem_euclid(std::f32::consts::TAU) / std::f32::consts::TAU * 65536.0) as u32 as u16).to_le_bytes());
    d
}
/// What a NODE_STAND says, for people.
pub fn stand_text(d: &[u8]) -> String {
    if d.len() < 14 {
        return "stands on no vehicle".into();
    }
    let i = |k: usize| i16::from_le_bytes([d[k], d[k + 1]]) as f32 / 256.0;
    format!("stands on vehicle {} at {:.2},{:.2},{:.2} of it", u16::from_le_bytes([d[0], d[1]]), i(6), i(8), i(10))
}

/// The words of sixm-share.dll (share.h) from what scenes_server.lua tells: one line at most is enough here.
#[derive(Default)]
struct SceneWords {
    peer: String,
    to: Vec<u8>,
    from: Option<u8>,
    scene: bool,
}
impl SceneWords {
    fn event(&mut self, name: &str, args: &[u8]) {
        match name {
            "scenes:lines" => {
                let at = |k: &[u8]| args.windows(k.len()).position(|w| w == k).map(|p| p + k.len());
                let host = at(b"host").and_then(|p| args.get(p)) == Some(&0xC3);
                self.peer = match (number(args, "id"), at(b"secret").and_then(|p| args.get(p + 2..p + 66))) {
                    (Some(id), Some(key)) => format!("peer={id}:{}:{}", String::from_utf8_lossy(key), if host { 'h' } else { 'g' }),
                    _ => String::new(),
                };
            }
            "scenes:audience" => self.to = args.get(2..).unwrap_or(&[]).to_vec(),
            "scenes:watch" => self.from = args.get(1).copied(),
            "scenes:over" => self.from = None,
            _ => {}
        }
    }
    fn text(&self, me: u16) -> String {
        let mut t = format!("me={me} {}", self.peer);
        self.to.iter().for_each(|i| t += &format!(" to={i}"));
        self.from.iter().for_each(|i| t += &format!(" from={i}"));
        t + if self.scene { " scene=1" } else { "" }
    }
}

/// The number under a key of a msgpack map somewhere in `b` (enough for our own scripts' events).
fn number(b: &[u8], key: &str) -> Option<f64> {
    let k: Vec<u8> = std::iter::once(0xA0 | key.len() as u8).chain(key.bytes()).collect();
    let v = &b[b.windows(k.len()).position(|w| w == k)? + k.len()..];
    let n = |len: usize| v.get(1..1 + len).map(|s| s.iter().fold(0u64, |a, &x| a << 8 | x as u64));
    Some(match *v.first()? {
        x @ 0..=0x7F => x as f64,
        x @ 0xE0..=0xFF => (x as i8) as f64,
        0xCA => f32::from_bits(n(4)? as u32) as f64,
        0xCB => f64::from_bits(n(8)?),
        0xCC => n(1)? as f64,
        0xCD => n(2)? as f64,
        0xCE => n(4)? as f64,
        0xD0 => n(1)? as i8 as f64,
        0xD1 => n(2)? as i16 as f64,
        0xD2 => n(4)? as i32 as f64,
        _ => return None,
    })
}

pub fn run(r: Rider) -> i32 {
    let sock = UdpSocket::bind("0.0.0.0:0").expect("socket");
    sock.set_nonblocking(true).expect("nonblocking");
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let say = |m: String| println!("ride: {:.1} s {m}", start.elapsed().as_secs_f32());
    let mut cl = Client::new(&r.name);
    cl.key = Some(r.name.bytes().map(|b| format!("{b:02x}")).chain(std::iter::repeat_n("0".into(), 64)).collect::<String>()[..64].into());
    let mut buf = [0u8; 1500];
    let (mut said, mut car, mut next_node) = (false, None::<u16>, 0u64);
    let mut seat_from: Option<u64> = None;
    let mut seated = false;
    let mut last = Pose::default();
    let mut thrown = None::<(u64, [f32; 3])>;
    let mut heard = std::collections::HashMap::new();
    let (mut knocked, mut knock_at) = (false, 0u64);
    let mut lying = 0usize;
    let (mut broke, mut swung, mut door_at) = (false, 0.0f32, 0u64);
    let (mut rolled, mut roll_at) = (false, 0u64);
    let mut stroke = 9u8;
    let mut echoed: Vec<u8> = Vec::new();
    let mut trained: Vec<u8> = Vec::new();
    let mut activity = Vec::new();
    let (mut finish, mut go, mut raced) = (None::<[f32; 2]>, None::<u64>, 0u64);
    let (mut burning, mut fire_at) = (0usize, None::<[f32; 3]>);
    let (mut words, mut wrote, mut can_at) = (SceneWords::default(), String::new(), 0u64);
    while ms() < r.seconds * 1000 {
        let now = ms();
        while let Ok((n, _)) = sock.recv_from(&mut buf) {
            cl.on_datagram(&buf[..n], now);
        }
        for d in cl.tick(now) {
            let _ = sock.send_to(&d, r.server);
        }
        if let Some(why) = &cl.refused {
            say(format!("FAIL refused: {why}"));
            return 1;
        }
        std::thread::sleep(Duration::from_millis(15));
        let Some(me) = cl.id else { continue };
        if !said {
            said = true;
            say(format!("welcome, id {me}"));
            cl.set_node(me, NODE_APPEARANCE, appearance(r.ped_model, 0));
            cl.hello_vehicles();
            if r.racer != 0.0 || !r.scenes.is_empty() {
                cl.send_blob(blob::KIND_HELLO_SCRIPTS, &[]);
            }
            cl.send_blob(blob::KIND_HELLO_OBJECTS, &[blob::OBJECTS_TRUE_BROKEN | blob::OBJECTS_MOVED]);
        }
        for (kind, body) in std::mem::take(&mut cl.blobs) {
            if let Some((name, args)) = (kind == blob::KIND_EVENT).then(|| blob::read_event(&body)).flatten() {
                if !r.scenes.is_empty() && name.starts_with("scenes:") {
                    words.event(&name, &args);
                    say(name.to_string());
                }
                match &name[..] {
                    "race:lobby" if finish.is_none() && !heard.contains_key(&(1, [0; 3])) => {
                        heard.insert((1, [0; 3]), 1);
                        let id = number(&args, "id").unwrap_or(0.0) as u8;
                        say(format!("asked to race {} m: joins race {id}", number(&args, "far").unwrap_or(0.0)));
                        cl.send_blob(blob::KIND_EVENT, &blob::event("race:join", &[0x91, id]));
                    }
                    "race:count" => {
                        finish = number(&args, "x").zip(number(&args, "y")).map(|(x, y)| [x as f32, y as f32]);
                        say(format!("countdown, the finish is {finish:?}"));
                    }
                    "race:go" => {
                        go = Some(now);
                        say("GO".into());
                    }
                    // money: [number, amount, name]; taken, except from one called "Refuser"
                    "money:get" => {
                        let ok = r.name != "Refuser";
                        say(format!("was given money ({}): {}", args.iter().map(|b| format!("{b:02x}")).collect::<String>(), if ok { "takes it" } else { "says no" }));
                        let n = args.get(1).copied().unwrap_or(0);
                        cl.send_blob(blob::KIND_EVENT, &blob::event("money:got", &[0x92, n, if ok { 0xC3 } else { 0xC2 }]));
                    }
                    "race:over" | "race:closed" => {
                        say(format!("{name}: {}", String::from_utf8_lossy(&args).chars().filter(|c| c.is_ascii_graphic() || *c == ' ').collect::<String>()));
                        go = None;
                    }
                    _ => {}
                }
            }
            if kind != blob::KIND_OBJ_MOVED {
                continue;
            }
            let Some((model, home, pos, flags)) = blob::read_obj_moved(&body) else { continue };
            let n = heard.entry((model, home.map(|v| (v * 4.0) as i32))).or_insert(0u32);
            *n += 1;
            if *n == 1 || flags & blob::MOVED_REST != 0 {
                say(format!("object 0x{model:08X} of {:.1},{:.1},{:.1} {} {:.2},{:.2},{:.2} (told {n} times)", home[0], home[1], home[2],
                    if flags & blob::MOVED_REST != 0 { "lies at" } else { "moves:" }, pos[0], pos[1], pos[2]));
            }
        }
        if !r.scenes.is_empty() {
            if words.peer.is_empty() && now >= can_at {
                can_at = now + 5000;
                cl.send_blob(blob::KIND_EVENT, &blob::event("scenes:can", &[&[0x91, 0xB0][..], b"0123456789abcdef"].concat()));
            }
            let on = now >= r.scene.0 * 1000 && now < r.scene.1 * 1000;
            if on != words.scene {
                words.scene = on;
                say(format!("its own cutscene: {on}"));
                cl.send_blob(blob::KIND_EVENT, &blob::event("scenes:state", &[0x92, if on { 0xC3 } else { 0xC2 }, 0xC2]));
            }
            let text = words.text(me);
            if text != wrote {
                let _ = std::fs::write(&r.scenes, &text);
                wrote = text;
            }
        }
        if !r.balls.is_empty() && now >= 6000 && now >= roll_at && !rolled {
            roll_at = now + 66;
            let f = ((now - 6000) as f32 / 3000.0).min(1.0);
            rolled = f >= 1.0;
            let gone = f * (2.0 - f); // slows down
            let n = r.balls.len();
            for (i, &(model, home)) in r.balls.iter().enumerate() {
                // over the cloth in four rows of four, 0.45 m apart along it and 0.25 m across
                let to = [-2838.7 + 0.45 * (i % 4) as f32, 834.2 + 0.25 * (i / 4) as f32];
                let pos = [home[0] + (to[0] - home[0]) * gone, home[1] + (to[1] - home[1]) * gone, home[2]];
                let (s, c) = (gone * 9.0 + i as f32).sin_cos();
                cl.send_blob(blob::KIND_OBJ_MOVED, &blob::obj_moved(model, home, pos, [s, 0.0, 0.0, c], rolled as u8));
                if rolled {
                    say(format!("ball {model:08X} {:.2},{:.2},{:.2} of {n}", pos[0], pos[1], pos[2]));
                }
            }
        }
        if now >= 6000 && !broke {
            broke = true;
            for &(model, p) in &r.breaks {
                cl.send_blob(blob::KIND_OBJ_STATE, &blob::obj_state(model, [p[0], p[1], p[2]], blob::OBJ_BROKEN | blob::OBJ_FRAG, 0, 0));
                say(format!("broke 0x{model:08X}"));
            }
        }
        let swing = if now < 6000 { None } else if now < 12000 { Some(((now - 6000) as f32 / 600.0).min(1.0)) } else { Some((1.0 - (now - 12000) as f32 / 600.0).max(0.0)) };
        if let Some(f) = swing.filter(|&f| f != swung && now >= door_at) {
            door_at = now + 100;
            swung = f;
            for &(model, p) in &r.doors {
                cl.send_blob(blob::KIND_OBJ_MOVED, &blob::obj_moved(model, [p[0], p[1], p[2]], [p[0], p[1], p[2]], [p[3] * f, 0.0, 0.0, 0.0], 2 | (f == 0.0 || f == 1.0) as u8));
                say(format!("door 0x{model:08X} {:.2}", p[3] * f));
            }
        }
        if now >= 3000 && lying < r.lying.len() {
            for &(model, home, pos) in r.lying[lying..].iter().take(10) {
                cl.send_blob(blob::KIND_OBJ_MOVED, &blob::obj_moved(model, home, pos, [0.0, 0.0, 0.0, 1.0], blob::MOVED_REST));
            }
            lying += 10;
            if lying >= r.lying.len() {
                say(format!("told where {} things lie", r.lying.len()));
            }
        }
        if let Some((model, home, by)) = r.loose {
            if now >= 6000 && now >= knock_at && !knocked {
                knock_at = now + 100;
                let f = ((now - 6000) as f32 / 1500.0).min(1.0);
                knocked = f >= 1.0;
                let pos = [home[0] + by[0] * f, home[1] + by[1] * f, home[2] + 4.0 * f * (1.0 - f)];
                let (s, c) = (f * std::f32::consts::FRAC_PI_4 * 5.0).sin_cos();  // ends on its side
                cl.send_blob(blob::KIND_OBJ_MOVED, &blob::obj_moved(model, home, pos, [s, 0.0, 0.0, c], knocked as u8));
                if knocked {
                    say(format!("knocked it to {:.2},{:.2},{:.2}", pos[0], pos[1], pos[2]));
                }
            }
        }
        let at = |cl: &Client, n: u16| cl.remotes.get(&n).and_then(|q| q.timeline.last_t().and_then(|t| q.timeline.at(t.wrapping_sub(LATE)).or_else(|| q.timeline.at(t))));
        let Some(pid) = cl.remotes.iter().find(|(_, q)| q.nodes.get(&NODE_IDENTITY).is_some_and(|(_, d)| d == r.target.as_bytes())).map(|(&n, _)| n) else { continue };
        let Some(them) = at(&cl, pid) else { continue };
        cl.set_node(me, NODE_ACTIVITY, vec![if now < r.phone * 1000 { 2 } else { 0 }, 0, 0, 0, 0, 0, 0, (now > 4000 && now < r.burn * 1000) as u8]);
        if let Some((_, d)) = cl.remotes.get(&pid).and_then(|q| q.nodes.get(&NODE_ACTIVITY)) {
            if *d != activity {
                activity = d.clone();
                say(format!("{} {}", r.target, match d.first() { Some(2) => "looks at the phone", Some(1) => "is in a scenario", _ => "does nothing special" }));
                say(format!("{} is {}on fire", r.target, if d.get(7).is_some_and(|f| f & 1 != 0) { "" } else { "not " }));
            }
        }
        if r.molotov && now > 5000 {
            let (t, b) = *thrown.get_or_insert_with(|| {
                let b = [them.pos[0] - 6.0, them.pos[1], them.pos[2] - 0.95];
                cl.event(me, vimp_proto::EVENT_EXPLOSION, vimp_proto::explosion(b, 2, 0), now);
                say("throws a molotov".into());
                (now, b)
            });
            let mut d = vec![0u8];
            if (600..8500).contains(&(now - t)) {
                d[0] = 1;
                for v in b {
                    d.extend_from_slice(&v.to_le_bytes());
                }
                d.extend_from_slice(&[0; 6]);
            }
            cl.set_node(me, NODE_FIRES, d);
        }
        if r.fires > 0 {
            let b = *fire_at.get_or_insert([them.pos[0] - 6.0, them.pos[1], them.pos[2] + 0.2]);
            let mut d = vec![0u8];
            if now < r.fires * 1000 {
                d[0] = 3;
                for v in b {
                    d.extend_from_slice(&v.to_le_bytes());
                }
                for o in [[0i16, 0, 0], [-64, 0, 0], [0, 64, 0]] {
                    for v in o {
                        d.extend_from_slice(&v.to_le_bytes());
                    }
                }
            }
            cl.set_node(me, NODE_FIRES, d);
        }
        if let Some((_, d)) = cl.remotes.get(&pid).and_then(|q| q.nodes.get(&NODE_FIRES)) {
            let n = d.first().copied().unwrap_or(0) as usize;
            if n != burning {
                burning = n;
                let f = |k: usize| d.get(k..k + 4).map(|b| f32::from_le_bytes([b[0], b[1], b[2], b[3]])).unwrap_or(0.0);
                say(format!("{} has {n} fire(s) burning, the first at {:.1},{:.1},{:.1}", r.target, f(1), f(5), f(9)));
            }
        }
        if let (Some(f), Some(_)) = (finish, go) {
            let (dx, dy) = (f[0] - last.pos[0], f[1] - last.pos[1]);
            let d = dx.hypot(dy);
            let dt = (now - raced.max(go.unwrap())) as f32 / 1000.0;
            raced = now;
            if d > 1.0 {
                last.pos[0] += dx / d * r.racer * dt;
                last.pos[1] += dy / d * r.racer * dt;
                last.vel = [dx / d * r.racer, dy / d * r.racer, 0.0];
                last.heading = (-dx).atan2(dy);
            } else {
                last.vel = [0.0; 3];
            }
            cl.send_move(me, last, now);
            continue;
        }
        if finish.is_some() {
            cl.send_move(me, last, now);
            continue;
        }
        if let Some([x, y, z, h]) = r.pool {
            last = Pose { pos: [x, y, z], heading: h, vel: [0.0; 3], flags: 0, rot: [0.0; 2], spin: None };
            cl.send_move(me, last, now);
            if std::env::var_os("VIMP_ECHO").is_some() {  // their own shot, as their game tells it
                let said = cl.remotes.get(&pid).and_then(|q| q.nodes.get(&NODE_CUE)).map(|(_, d)| d.clone()).unwrap_or_else(|| vec![0]);
                if said != echoed {
                    say(format!("echo: {said:?}"));
                    cl.set_node(me, NODE_CUE, said.clone());
                    echoed = said;
                }
                const NODE_WORKOUT: u8 = 29; // the client's workoutmath.h
                let sport = cl.remotes.get(&pid).and_then(|q| q.nodes.get(&NODE_WORKOUT)).map(|(_, d)| d.clone()).unwrap_or_else(|| vec![0]);
                if sport != trained {
                    if sport.first() != trained.first() || sport.get(1) != trained.get(1) {
                        say(format!("trains: {sport:?}"));
                    }
                    cl.set_node(me, NODE_WORKOUT, sport.clone());
                    trained = sport;
                }
                if now >= next_node {
                    next_node = now + 1000;
                    let held = if std::env::var_os("VIMP_NO_CUE").is_some() { 0 } else { 0x25DC_BACC };
                    cl.set_node(me, vimp_proto::NODE_WEAPON, vimp_proto::weapon(held, false));
                }
                continue;
            }
            let k = now % 10_000;
            let stage: u8 = match k { 0..=3999 => 0, 4000..=6999 => 1, 7000..=8499 => 2, 8500..=8849 => 3, _ => 0 };
            if now >= next_node || stage != stroke {
                next_node = now + 100;
                if stage != stroke {
                    stroke = stage;
                    say(format!("pool: {}", ["stands", "leans in", "draws the cue back", "strikes"][stage as usize]));
                }
                let mut w = vimp_proto::weapon(0x25DC_BACC, stage > 0 && r.seconds % 2 == 0); // an odd --seconds: without aiming
                if stage > 0 && r.seconds % 2 == 0 {
                    for v in [x - h.sin() * 1.2, y + h.cos() * 1.2, z - 0.1] {
                        w.extend_from_slice(&v.to_le_bytes());
                    }
                }
                cl.set_node(me, vimp_proto::NODE_WEAPON, w);
                let mut d = vec![stage]; // the client's cuemath.h
                if stage > 0 {
                    let back = match stage { 1 => 0, 2 => ((k - 7000) as i16 / 4).min(110), _ => 110 }; // mm
                    d.extend_from_slice(&back.to_le_bytes());
                }
                cl.set_node(me, NODE_CUE, d);
            }
            continue;
        }
        if car.is_none() {
            // near them first: only then does the server tell us of what is there
            last = them;
            last.pos[0] -= 3.0;
            if r.car_model == 1 && r.off[2] == 0.0 {
                last.pos[0] += r.off[0];
                last.pos[1] += r.off[1];
            }
            cl.send_move(me, last, now);
            let mut all: Vec<(f32, u16)> = cl.remotes.iter()
                .filter(|(_, q)| q.kind == ENTITY_VEHICLE && q.nodes.get(&NODE_APPEARANCE).and_then(|(_, d)| read_appearance(d)).is_some_and(|a| a.0 == r.car_model))
                .filter_map(|(&n, _)| at(&cl, n).map(|p| ((p.pos[0] - them.pos[0]).hypot(p.pos[1] - them.pos[1]), n))).collect();
            all.sort_by(|a, b| a.0.total_cmp(&b.0));
            if let Some(&(m, n)) = all.first() {
                car = Some(n);
                say(format!("stands on vehicle {n}, {m:.1} m from {}", r.target));
            }
            continue;
        }
        let net = car.unwrap();
        let Some(v) = at(&cl, net) else {
            say(format!("vehicle {net} is gone"));
            car = None;
            continue;
        };
        if let Some((from, to)) = r.seat {
            let ms = now.saturating_sub(*seat_from.get_or_insert(now));
            let t = ms / 1000;
            let want = t >= from && t < to;
            // As a player does: 3.4 s of climbing in, said by the motion node, before the seat.
            let climbs = !want && ms + 3400 >= from * 1000 && ms < from * 1000;
            if now >= next_node && (climbs || want) {
                next_node = now + 500;
                cl.set_node(me, vimp_proto::NODE_MOTION, vimp_proto::motion(0, if climbs { 2 } else { 0 }, if climbs { net } else { 0 }, 0));
            }
            if want != seated {
                seated = want;
                say(format!("{} vehicle {net}", if want { "gets into the passenger seat of" } else { "gets out of" }));
                if want {
                    cl.event(me, EVENT_ENTER_VEHICLE, vehicle(net, 0), now);
                } else {
                    cl.event(me, EVENT_LEAVE_VEHICLE, vehicle(net, 0), now);
                }
                cl.request_seat(net, 0, want);
                cl.set_node(me, NODE_VEHICLE, if want { vehicle(net, 0) } else { vehicle(0, 0) });
            }
            let (s, c) = v.heading.sin_cos();
            let (x, y) = if want { (0.4, 0.0) } else { (1.9, 0.2) };
            let pos = [v.pos[0] + x * c - y * s, v.pos[1] + x * s + y * c, v.pos[2]];
            last = Pose { pos, heading: v.heading, vel: v.vel, flags: if want { F_VEHICLE } else { 0 }, rot: [0.0; 2], spin: None };
            cl.send_move(me, last, now);
            continue;
        }
        let mut off = r.off;
        let mut face = 0.0f32;
        if r.walk {
            let k = (now as f32 / 1000.0) % 4.0; // 1 m either way at 1 m/s
            let (y, back) = if k < 2.0 { (k - 1.0, false) } else { (3.0 - k, true) };
            off[1] += y;
            face = if back { std::f32::consts::PI } else { 0.0 };
        }
        let (s, c) = v.heading.sin_cos();
        let pos = [v.pos[0] + off[0] * c - off[1] * s, v.pos[1] + off[0] * s + off[1] * c, v.pos[2] + off[2]];
        last = Pose { pos, heading: v.heading + face, vel: v.vel, flags: if r.walk { 1 } else { 0 }, rot: [0.0; 2], spin: None };
        cl.send_move(me, last, now);
        if now >= next_node {
            next_node = now + if r.walk { 100 } else { 100_000 };
            if let Some(t) = cl.server_now(now) {
                cl.set_node(me, NODE_STAND, stand_node(net, t, off, face));
            }
        }
    }
    let _ = last;
    for d in [cl.bye()] {
        let _ = sock.send_to(&d, r.server);
    }
    say("done".into());
    0
}
