//! `--scenario car --for <player>`: a scripted second player for tests with one game (tools/test-bot-car.ps1).
//!
//! The bot joins, waits for the player named `--for`, claims a car 8 m east of them, asks for its wheel, gets in
//! and drives it for `--drive` seconds along a line (back and forth, 20 m) or a circle (10 m), sending known
//! pitch and roll (radians, 4 s each): 0/0, -0.05/0, +0.05/0, 0/-0.05, 0/+0.05, so the game's
//! "car N: rot sent p/r/y ... vs shown ..." lines can be checked against them. Then it stops, gets out and lets
//! the wheel go (the server may hand the car over), walks off, and starts over from the same address with a new
//! session number (as a game that joins again does), stands 10 s and says bye.
//!
//! Every step prints one line starting with "scenario:", with the time since the start in seconds.

use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use vimp_proto::client::Client;
use vimp_proto::{
    appearance, vehicle, Pose, ENTITY_VEHICLE, EVENT_ENTER_VEHICLE, EVENT_LEAVE_VEHICLE, F_VEHICLE, NODE_APPEARANCE,
    NODE_IDENTITY, NODE_VEHICLE,
};

pub struct Scenario {
    pub server: SocketAddr,
    pub name: String,
    pub target: String,
    pub path: String,
    pub drive_s: u64,
    /// Metres a second along the line or the circle (5 by default); `--path park` stands still.
    pub speed: f32,
    pub ped_model: u64,
    pub car_model: u64,
    /// Give up waiting for the player after this many seconds.
    pub wait_s: u64,
    /// Its car comes this many ms after it was driven, as over the internet.
    pub lag: u32,
    pub bail: bool,
    pub lean: bool,
    /// With lean: how much higher than a car its middle is (a bike's: lower).
    pub up: f32,
    /// With lean: the lean (rad) at which his stick is all the way over; 100: he does not steer.
    pub stick: f32,
    /// Each datagram takes up to this many ms more, each another; and this share of them (percent) is lost.
    pub jitter: u32,
    pub loss: u32,
    /// Where it really was goes to this file: ms, x, y, heading, speed.
    pub truth: Option<String>,
    /// The ground on its way: lines of ms, height, pitch, roll. Without it the car keeps the height it starts at.
    pub ground: Option<String>,
}

/// The pitch and roll sent, 4 s each, in a loop.
pub const ROTS: [[f32; 2]; 5] = [[0.0, 0.0], [-0.05, 0.0], [0.05, 0.0], [0.0, -0.05], [0.0, 0.05]];

/// The car's pose `t` seconds into the drive, from `c` (the start).
pub fn drive_pose(c: [f32; 3], path: &str, t: f32) -> Pose {
    drive_pose_at(c, path, t, 5.0)
}

/// As `drive_pose`, at `speed` m/s; `park`: standing at the start, heading north, engine on (the wheel held).
pub fn drive_pose_at(c: [f32; 3], path: &str, t: f32, speed: f32) -> Pose {
    if path == "park" {
        return Pose { pos: c, heading: 0.0, vel: [0.0; 3], flags: F_VEHICLE, rot: [0.0; 2], spin: None };
    }
    if path == "far" || path.starts_with("wall") {
        // Straight on over the airfield (heading 2.40): 3 s to get to the speed, then at it, then standing after 500 m
        // (wall[:metres[:heading]]: after 120 m, dead at once, as a car that hits a wall).
        let mut say = path.split(':').skip(1).filter_map(|v| v.parse::<f32>().ok());
        let end = say.next().unwrap_or(if path == "far" { 500.0 } else { 120.0 });
        let (h, ramp) = (say.next().unwrap_or(2.40), 3.0f32);
        let run = if t < ramp { speed * t * t / (2.0 * ramp) } else { speed * (t - ramp / 2.0) };
        let v = if run >= end { 0.0 } else { speed * (t / ramp).min(1.0) };
        let (run, d) = (run.min(end), [-h.sin(), h.cos()]);
        return Pose { pos: [c[0] + d[0] * run, c[1] + d[1] * run, c[2]], heading: h, vel: [d[0] * v, d[1] * v, 0.0], flags: F_VEHICLE, rot: [0.0; 2], spin: None };
    }
    if path == "town" {
        return town_pose(c, t);
    }
    if path == "north" {
        // 25 m north, 2 s still, back in reverse, 2 s still: something to stand on that keeps its heading. Speeds up and
        // slows down over 2 s, as a car does.
        let (run, ramp) = (25.0f32, 2.0f32);
        let dur = run / speed + ramp;
        let half = |t: f32| -> (f32, f32) {
            if t >= dur { return (run, 0.0); }
            let a = speed / ramp;
            if t < ramp { (a * t * t / 2.0, a * t) }
            else if t < dur - ramp { (speed * ramp / 2.0 + speed * (t - ramp), speed) }
            else { let l = dur - t; (run - a * l * l / 2.0, a * l) }
        };
        let k = t % (2.0 * (dur + 2.0));
        let (y, v) = if k < dur + 2.0 { half(k) } else { let (y, v) = half(k - dur - 2.0); (run - y, -v) };
        return Pose { pos: [c[0], c[1] + y, c[2]], heading: 0.0, vel: [0.0, v, 0.0], flags: F_VEHICLE, rot: [0.0; 2], spin: None };
    }
    let (pos, vel) = if path == "circle" {
        let r = 10.0f32;
        let w = speed / r;
        let a = w * t;
        ([c[0] + r * a.cos() - r, c[1] + r * a.sin(), c[2]], [-r * w * a.sin(), r * w * a.cos(), 0.0])
    } else {
        // 20 m east and back.
        let s = speed;
        let k = (t * s) % 40.0;
        let (x, v) = if k < 20.0 { (k, s) } else { (40.0 - k, -s) };
        ([c[0] + x, c[1], c[2]], [v, 0.0, 0.0])
    };
    let heading = (-vel[0]).atan2(vel[1]);  // radians, as the game's: 0 north, counter-clockwise
    let rot = if speed < 4.0 { [0.0; 2] } else { ROTS[((t / 4.0) as usize) % ROTS.len()] };
    Pose { pos, heading, vel, flags: F_VEHICLE, rot, spin: None }
}

/// `--path town`: driving as people drive: off the line, a weave, brakes, a tight bend, off again, a full stop, back in
/// reverse. Each part: seconds, m/s more a second, and how it bends (1/m).
const TOWN: [(f32, f32, f32); 12] = [
    (3.0, 7.0, 0.0), (1.0, 0.0, 0.0), (0.7, 0.0, 0.02), (1.4, 0.0, -0.02), (0.7, 0.0, 0.02), (1.6, -8.0, 0.0),
    (2.3, 0.0, 0.085), (2.0, 6.0, 0.0), (2.25, -9.0, 0.0), (1.0, 0.0, 0.0), (1.5, -4.0, 0.05), (1.5, 4.0, 0.05),
];
fn town_pose(c: [f32; 3], t: f32) -> Pose {
    let (mut x, mut y, mut h, mut v, mut left) = (c[0], c[1], 2.40f32, 0.0f32, t);
    'all: for (dur, more, bend) in TOWN {
        let mut done = 0.0;
        while done < dur {
            if left <= 0.0 {
                break 'all;
            }
            let dt = 0.005f32.min(left);
            v += more * dt;
            if more < 0.0 && bend == 0.0 {
                v = v.max(0.0); // brakes do not drive it back
            }
            h += v * bend * dt;
            x -= h.sin() * v * dt;
            y += h.cos() * v * dt;
            done += dt;
            left -= dt;
        }
    }
    if left > 0.0 {
        v = 0.0;
    }
    Pose { pos: [x, y, c[2]], heading: h, vel: [-h.sin() * v, h.cos() * v, 0.0], flags: F_VEHICLE, rot: [0.0; 2], spin: None }
}

struct Net {
    sock: UdpSocket,
    server: SocketAddr,
    buf: [u8; 1500],
    jitter: u32,
    loss: u32,
    seed: u32,
    late: Vec<(u64, Vec<u8>)>,
}

impl Net {
    fn pump(&mut self, cl: &mut Client, now: u64) {
        while let Ok((n, _)) = self.sock.recv_from(&mut self.buf) {
            cl.on_datagram(&self.buf[..n], now);
        }
        for d in cl.tick(now) {
            if self.jitter == 0 && self.loss == 0 {
                let _ = self.sock.send_to(&d, self.server);
                continue;
            }
            if self.dice() % 100 >= self.loss {
                let more = self.dice() % (self.jitter + 1);
                self.late.push((now + more as u64, d));
            }
        }
        for (_, d) in self.late.iter().filter(|l| l.0 <= now) {
            let _ = self.sock.send_to(d, self.server);
        }
        self.late.retain(|l| l.0 > now);
    }
    fn dice(&mut self) -> u32 {
        self.seed ^= self.seed << 13;
        self.seed ^= self.seed >> 17;
        self.seed ^= self.seed << 5;
        self.seed >> 4
    }
}

fn find(cl: &Client, target: &str) -> Option<(u16, Pose)> {
    cl.remotes.iter().find_map(|(&id, r)| {
        let name = r.nodes.get(&NODE_IDENTITY).map(|(_, d)| String::from_utf8_lossy(d).to_string())?;
        if name != target {
            return None;
        }
        let t = r.timeline.last_t()?;
        Some((id, r.timeline.at(t)?))
    })
}

fn new_client(name: &str) -> Client {
    let mut cl = Client::new(name);
    cl.key = Some(format!("bot{}", name.bytes().map(|b| format!("{b:02x}")).collect::<String>()).chars().chain("0".repeat(16).chars()).take(64).collect());
    cl
}

/// Runs the scenario; the process exit code: 0 all steps done, 1 a step timed out (printed).
pub fn run(s: Scenario) -> i32 {
    let sock = UdpSocket::bind("0.0.0.0:0").expect("socket");
    sock.set_nonblocking(true).expect("nonblocking");
    let mut net = Net { sock, server: s.server, buf: [0u8; 1500], jitter: s.jitter, loss: s.loss, seed: 0x2545_F491, late: Vec::new() };
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let say = |m: String| println!("scenario: {:.1} s {m}", start.elapsed().as_secs_f32());
    let step = Duration::from_millis(50);
    let mut cl = new_client(&s.name);

    // 1. In.
    let until = |limit_s: u64, t0: u64, now: u64| now - t0 > limit_s * 1000;
    let t0 = ms();
    while cl.id.is_none() {
        let now = ms();
        net.pump(&mut cl, now);
        if let Some(r) = &cl.refused {
            say(format!("FAIL refused: {r}"));
            return 1;
        }
        if until(15, t0, now) {
            say("FAIL no welcome in 15 s".into());
            return 1;
        }
        std::thread::sleep(step);
    }
    let me = cl.id.unwrap();
    say(format!("welcome, id {me} (session {:016X})", cl.session));
    cl.set_node(me, NODE_APPEARANCE, appearance(s.ped_model, 0));
    cl.hello_vehicles();

    // 2. The player.
    let t0 = ms();
    let (pid, ppose) = loop {
        let now = ms();
        net.pump(&mut cl, now);
        if let Some(f) = find(&cl, &s.target) {
            break f;
        }
        if until(s.wait_s, t0, now) {
            let seen: Vec<String> = cl
                .remotes
                .iter()
                .map(|(id, r)| {
                    let n = r.nodes.get(&NODE_IDENTITY).map(|(_, d)| String::from_utf8_lossy(d).to_string());
                    format!("#{id} {n:?} pose {}", r.timeline.last_t().is_some())
                })
                .collect();
            say(format!("FAIL no player named {} in {} s (seen: {})", s.target, s.wait_s, seen.join(", ")));
            return 1;
        }
        std::thread::sleep(step);
    };
    let c = [ppose.pos[0] + 8.0, ppose.pos[1], ppose.pos[2]];
    say(format!("found {} (id {pid}) at {:.1},{:.1},{:.1}; the car starts at {:.1},{:.1},{:.1}", s.target,
        ppose.pos[0], ppose.pos[1], ppose.pos[2], c[0], c[1], c[2]));
    let standing = Pose { pos: [c[0], c[1] - 2.0, c[2]], ..Pose::default() };

    // 3. The car: claimed, its model said, the wheel asked for.
    cl.claim(1, ENTITY_VEHICLE);
    let t0 = ms();
    let car = loop {
        let now = ms();
        cl.send_move(me, standing, now);
        net.pump(&mut cl, now);
        if let Some(&n) = cl.mine.get(&1) {
            break n;
        }
        if until(10, t0, now) {
            say("FAIL the server gave the car no id in 10 s".into());
            return 1;
        }
        std::thread::sleep(step);
    };
    cl.set_node(car, NODE_APPEARANCE, appearance(s.car_model, 0));
    say(format!("car {car} announced, model 0x{:016X}", s.car_model));
    // Stand by it 3 s (the game makes its copy), then the wheel.
    let t0 = ms();
    while !until(3, t0, ms()) {
        let now = ms();
        cl.send_move(me, standing, now);
        cl.send_vehicle_move(car, Pose { pos: c, heading: 0.0, ..Pose::default() }, now);
        net.pump(&mut cl, now);
        std::thread::sleep(step);
    }
    cl.request_seat(car, -1, true);
    let now = ms();
    cl.event(me, EVENT_ENTER_VEHICLE, vehicle(car, -1), now);
    cl.set_node(me, NODE_VEHICLE, vehicle(car, -1));
    say(format!("in car {car}, seat -1 (asked the server for the wheel)"));

    // 4. Drive.
    let t0 = ms();
    let mut last_rot = usize::MAX;
    let mut stood = Vec::new();
    let mut stood_at = 0;
    let mut truth = String::new();
    let mut steer_at = 0;
    let ground: Vec<[f32; 4]> = s.ground.as_ref().and_then(|f| std::fs::read_to_string(f).ok()).map_or(Vec::new(), |x| {
        x.lines().filter_map(|l| { let v: Vec<f32> = l.split(',').filter_map(|n| n.trim().parse().ok()).collect(); v.try_into().ok() }).collect()
    });
    say(format!("driving {} s along a {}", s.drive_s, s.path));
    while !until(s.drive_s, t0, ms()) {
        let now = ms();
        let t = now.saturating_sub(t0 + s.lag as u64) as f32 / 1000.0;
        let mut p = drive_pose_at(c, if s.path == "echo" { "park" } else { &s.path }, t, s.speed);
        if let Some(k) = ground.iter().rposition(|g| g[0] <= t * 1000.0) {
            let (a, b) = (ground[k], ground[(k + 1).min(ground.len() - 1)]);
            let f = if b[0] > a[0] { ((t * 1000.0 - a[0]) / (b[0] - a[0])).min(1.0) } else { 0.0 };
            p.pos[2] = a[1] + (b[1] - a[1]) * f;
            p.vel[2] = if b[0] > a[0] && f < 1.0 { (b[1] - a[1]) / (b[0] - a[0]) * 1000.0 } else { 0.0 };
            p.rot = [a[2] + (b[2] - a[2]) * f, a[3] + (b[3] - a[3]) * f];
        }
        if s.lean {
            // A bike: it leans into its bend, and says how fast it turns, as a real one's rider does.
            let turn = |t: f32| {
                let (a, b) = (drive_pose_at(c, &s.path, (t - 0.4).max(0.0), s.speed), drive_pose_at(c, &s.path, t + 0.4, s.speed));
                let d = b.heading - a.heading;
                d.sin().atan2(d.cos()) / 0.8
            };
            let lean = |t: f32| {
                let q = drive_pose_at(c, &s.path, t.max(0.0), s.speed);
                -(q.vel[0].hypot(q.vel[1]) * turn(t) / 9.81).atan()
            };
            p.rot[1] = lean(t);
            p.pos[2] += s.up - 0.47 * (1.0 - lean(t).cos());
            p.spin = Some([0.0, (lean(t + 0.05) - lean(t - 0.05)) / 0.1, turn(t)]);
        }
        if s.path == "echo" {
            // The player's own car again, 0.7 s behind in its tracks: real driving over real ground (5 m beside it while it stands).
            let theirs = cl.remotes.get(&pid).and_then(|r| r.nodes.get(&NODE_VEHICLE)).and_then(|n| vimp_proto::read_vehicle(&n.1));
            let at = cl.server_now(now).map(|t| t.wrapping_sub(700));
            let q = theirs.filter(|v| v.0 != 0).and_then(|v| cl.remotes.get(&v.0)).zip(at).and_then(|(r, t)| r.timeline.at(t));
            if let Some(q) = q {
                p = q;
                let beside = if p.vel[0].hypot(p.vel[1]) < 6.0 { 5.0 } else { 0.0 };
                p.pos[0] += beside * p.heading.cos();
                p.pos[1] += beside * p.heading.sin();
                p.flags = F_VEHICLE;
            }
        }
        if let Some((_, d)) = cl.remotes.get(&pid).and_then(|r| r.nodes.get(&crate::rider::NODE_STAND)) {
            if *d != stood && now >= stood_at {
                stood = d.clone();
                stood_at = now + 500;
                say(format!("{} {}", s.target, crate::rider::stand_text(d)));
            }
        }
        let k = ((t / 4.0) as usize) % ROTS.len();
        if k != last_rot {
            last_rot = k;
            say(format!("rot sent p/r {:.3}/{:.3} (heading {:.3})", p.rot[0], p.rot[1], p.heading));
        }
        if s.truth.is_some() {
            use std::fmt::Write;
            let v = p.vel[0] * -p.heading.sin() + p.vel[1] * p.heading.cos();
            let _ = writeln!(truth, "{},{:.3},{:.3},{:.4},{:.2}", (t * 1000.0) as u64, p.pos[0], p.pos[1], p.heading, v);
        }
        if s.lean && now >= steer_at {
            // His stick: over as far as he leans (left negative), and on the gas.
            steer_at = now + 100;
            cl.set_node(car, vimp_proto::NODE_CONTROLS, vimp_proto::controls(p.rot[1] / s.stick, 0.5, 0.0, 0.0));
        }
        cl.send_vehicle_move(car, p, now - s.lag as u64);
        cl.send_move(me, Pose { flags: F_VEHICLE, rot: [0.0; 2], ..p }, now - s.lag as u64);
        net.pump(&mut cl, now);
        std::thread::sleep(step);
    }
    if let Some(f) = &s.truth {
        let _ = std::fs::write(f, &truth);
    }
    let owner = cl.owners.get(&car).map(|o| o.0).unwrap_or(me);  // told only when it changes: ours until then
    say(format!("drove; car {car}'s owner #{owner}, its wheel held by {:?} as the server says", cl.seats.get(&(car, -1))));

    if s.path == "north" {
        // Nothing left behind: the next run starts on an empty road.
        cl.release(1);
        let t0 = ms();
        while !until(1, t0, ms()) {
            net.pump(&mut cl, ms());
            std::thread::sleep(step);
        }
        let _ = net.sock.send_to(&cl.bye(), s.server);
        say(format!("car {car} taken away, bye"));
        return 0;
    }
    if s.bail {
        // It jumps out at speed: tumbles to a stop beside its car's way, lies, gets up and walks off; the car rolls on.
        let p0 = drive_pose_at(c, &s.path, s.drive_s as f32, s.speed);
        let v = p0.vel[0].hypot(p0.vel[1]);
        let (f, l) = ([-p0.heading.sin(), p0.heading.cos()], [-p0.heading.cos(), -p0.heading.sin()]);
        let now = ms();
        cl.event(me, EVENT_LEAVE_VEHICLE, vehicle(car, -1), now);
        cl.set_node(me, NODE_VEHICLE, vehicle(0, 0));
        cl.request_seat(car, -1, false);
        cl.set_node(me, vimp_proto::NODE_MOTION, vimp_proto::motion(vimp_proto::MOTION_RAGDOLL, 0, 0, 0));
        say(format!("BAIL at {v:.1} m/s"));
        let (t0, slide) = (ms(), 1.3f32);
        let mut up = false;
        while !until(11, t0, ms()) {
            let now = ms();
            let t = (now - t0) as f32 / 1000.0;
            let k = t.min(slide);
            let run = v * 0.8 * (k - k * k / (2.0 * slide));
            let walk = (t - 7.0).max(0.0) * 1.4;
            let at = [p0.pos[0] + f[0] * run + l[0] * (1.6 + walk), p0.pos[1] + f[1] * run + l[1] * (1.6 + walk), p0.pos[2]];
            let g = v * 0.8 * (1.0 - k / slide);
            let w = if walk > 0.0 { 1.4 } else { 0.0 };
            if !up && t > 3.0 {
                up = true;
                cl.set_node(me, vimp_proto::NODE_MOTION, vimp_proto::motion(vimp_proto::MOTION_IDLE, 0, 0, 0));
                say("UP".into());
            }
            let heading = if w > 0.0 { p0.heading + std::f32::consts::FRAC_PI_2 } else { p0.heading };
            cl.send_move(me, Pose { pos: at, heading, vel: [f[0] * g + l[0] * w, f[1] * g + l[1] * w, 0.0], ..Pose::default() }, now);
            let (stop_s, kc) = (v / 3.0, t.min(v / 3.0));
            let (cr, cv) = (v * (kc - kc * kc / (2.0 * stop_s)), v * (1.0 - kc / stop_s));
            cl.send_vehicle_move(car, Pose { pos: [p0.pos[0] + f[0] * cr, p0.pos[1] + f[1] * cr, p0.pos[2]], vel: [f[0] * cv, f[1] * cv, 0.0], rot: [0.0; 2], flags: 0, ..p0 }, now);
            net.pump(&mut cl, now);
            std::thread::sleep(step);
        }
        cl.release(1);
        let _ = net.sock.send_to(&cl.bye(), s.server);
        return 0;
    }
    // 5. Out: the wheel let go; the car stays where it stopped.
    let stop = drive_pose_at(c, &s.path, s.drive_s as f32, s.speed);
    let now = ms();
    cl.event(me, EVENT_LEAVE_VEHICLE, vehicle(car, -1), now);
    cl.set_node(me, NODE_VEHICLE, vehicle(0, 0));
    cl.request_seat(car, -1, false);
    say(format!("out of car {car} at {:.1},{:.1},{:.1}", stop.pos[0], stop.pos[1], stop.pos[2]));
    let off = Pose { pos: [stop.pos[0], stop.pos[1] - 4.0, stop.pos[2]], ..Pose::default() };
    let t0 = ms();
    while !until(8, t0, ms()) {
        let now = ms();
        cl.send_move(me, off, now);
        if cl.driving.contains_key(&car) || cl.mine.values().any(|&n| n == car) {
            cl.send_vehicle_move(car, Pose { flags: 0, rot: [0.0; 2], vel: [0.0; 3], ..stop }, now);
        }
        net.pump(&mut cl, now);
        std::thread::sleep(step);
    }
    say(format!("after getting out: car {car}'s owner #{}, its wheel held by {:?}",
        cl.owners.get(&car).map(|o| o.0).unwrap_or(me), cl.seats.get(&(car, -1))));

    // 6. Start over from the same address, a new session number.
    let old = cl.session;
    cl = new_client(&s.name);
    let t0 = ms();
    while cl.id.is_none() {
        let now = ms();
        net.pump(&mut cl, now);
        if until(15, t0, now) {
            say("FAIL no welcome after starting over".into());
            return 1;
        }
        std::thread::sleep(step);
    }
    let me2 = cl.id.unwrap();
    say(format!("started over: id {me2} (was {me}), session {:016X} (was {old:016X})", cl.session));
    cl.set_node(me2, NODE_APPEARANCE, appearance(s.ped_model, 0));
    let t0 = ms();
    while !until(10, t0, ms()) {
        let now = ms();
        cl.send_move(me2, off, now);
        net.pump(&mut cl, now);
        std::thread::sleep(step);
    }
    let _ = net.sock.send_to(&cl.bye(), s.server);
    say("done: bye sent".into());
    0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_drive_sends_the_known_angles_in_turn() {
        let c = [0.0, 0.0, 0.0];
        for (k, want) in ROTS.iter().enumerate() {
            let p = drive_pose(c, "line", k as f32 * 4.0 + 1.0);
            assert_eq!(&p.rot, want);
        }
        assert_eq!(drive_pose(c, "line", 21.0).rot, ROTS[0]);
    }

    #[test]
    fn the_line_goes_20_m_and_back_and_the_circle_starts_at_the_start() {
        let c = [10.0, 5.0, 1.0];
        let p = drive_pose(c, "line", 2.0);
        assert!((p.pos[0] - 20.0).abs() < 1e-4 && p.vel[0] > 0.0);
        let p = drive_pose(c, "line", 6.0);
        assert!((p.pos[0] - 20.0).abs() < 1e-4 && p.vel[0] < 0.0);
        let p = drive_pose(c, "circle", 0.0);
        assert!((p.pos[0] - c[0]).abs() < 1e-4 && (p.pos[1] - c[1]).abs() < 1e-4);
        // Heading along the way: east is -pi/2 in the game's count.
        let p = drive_pose(c, "line", 1.0);
        assert!((p.heading + std::f32::consts::FRAC_PI_2).abs() < 1e-4, "{}", p.heading);
    }
}
