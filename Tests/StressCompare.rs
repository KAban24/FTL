// Rust standard-library equivalent of the four C++ stress workloads.
// Prepared for environments where rustc is installed. It was not compiled or
// measured in the environment that produced STRESS_REPORT.md (rustc absent).
//
// Build: rustc -O Tests/StressCompare.rs -o stress_compare_rs
// Run:   ./stress_compare_rs [trials]

use std::collections::HashMap;
use std::time::Instant;

const LABEL: &str = "rust_release";

struct Rng {
    state: u64,
}

impl Rng {
    fn new(seed: u64) -> Self {
        Self {
            state: if seed != 0 { seed } else { 0x9E37_79B9_7F4A_7C15 },
        }
    }

    fn next(&mut self) -> u64 {
        let mut x = self.state;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.state = x;
        x
    }
}

fn mix(mut hash: u64, value: u64) -> u64 {
    hash ^= value
        .wrapping_add(0x9E37_79B9_7F4A_7C15)
        .wrapping_add(hash << 6)
        .wrapping_add(hash >> 2);
    hash
}

#[derive(Clone, Copy)]
struct Entity {
    x: i32,
    y: i32,
    vx: i32,
    vy: i32,
    hp: i32,
    score: i32,
    team: u32,
}

fn cell_key(cx: i32, cy: i32) -> u64 {
    ((cx as u32 as u64) << 32) | (cy as u32 as u64)
}

fn run_entity_sim() -> u64 {
    const ENTITIES: usize = 1024;
    const TICKS: usize = 2000;
    const WORLD: i32 = 512;
    const GRID_DIM: i32 = 32;

    let mut rng = Rng::new(0x1234_ABCD_9876_FEDC);
    let mut entities: Vec<Entity> = Vec::with_capacity(ENTITIES);
    for i in 0..ENTITIES {
        let mut e = Entity {
            x: (rng.next() % WORLD as u64) as i32,
            y: (rng.next() % WORLD as u64) as i32,
            vx: (rng.next() % 5) as i32 - 2,
            vy: (rng.next() % 5) as i32 - 2,
            hp: 24,
            score: 0,
            team: (i & 3) as u32,
        };
        if e.vx == 0 {
            e.vx = 1;
        }
        if e.vy == 0 {
            e.vy = -1;
        }
        entities.push(e);
    }

    let mut grid: HashMap<u64, i32> = HashMap::with_capacity(1024);
    for tick in 0..TICKS {
        grid.clear();
        for e in entities.iter_mut() {
            e.x += e.vx;
            if e.x < 0 {
                e.x = -e.x;
                e.vx = -e.vx;
            } else if e.x >= WORLD {
                e.x = 2 * WORLD - 2 - e.x;
                e.vx = -e.vx;
            }
            e.y += e.vy;
            if e.y < 0 {
                e.y = -e.y;
                e.vy = -e.vy;
            } else if e.y >= WORLD {
                e.y = 2 * WORLD - 2 - e.y;
                e.vy = -e.vy;
            }
            let key = cell_key(e.x >> 4, e.y >> 4);
            *grid.entry(key).or_insert(0) += 1;
        }
        for i in 0..entities.len() {
            let e = &mut entities[i];
            let cx = e.x >> 4;
            let cy = e.y >> 4;
            let mut neighbours = 0i32;
            for dy in -1..=1 {
                for dx in -1..=1 {
                    let nx = (cx + dx + GRID_DIM) & (GRID_DIM - 1);
                    let ny = (cy + dy + GRID_DIM) & (GRID_DIM - 1);
                    if let Some(count) = grid.get(&cell_key(nx, ny)) {
                        neighbours += *count;
                    }
                }
            }
            neighbours -= 1;
            if neighbours > 0 {
                e.score += neighbours * 3;
                let damage = if neighbours > 4 { 4 } else { neighbours };
                e.hp -= damage;
                if e.hp <= 0 {
                    e.hp = 16;
                    e.score += 10;
                    let mix_value = (i as u32)
                        .wrapping_mul(2_654_435_761)
                        .wrapping_add((tick as u32).wrapping_mul(40_503));
                    let mask = (WORLD - 1) as u32;
                    e.x = (mix_value & mask) as i32;
                    e.y = ((mix_value >> 9) & mask) as i32;
                    e.vx = if mix_value & 1 != 0 { 1 } else { -1 };
                    e.vy = if mix_value & 2 != 0 { 1 } else { -1 };
                }
            }
        }
    }

    let mut checksum = 0xCBF2_9CE4_8422_2325u64;
    for e in &entities {
        checksum = mix(checksum, e.x as u32 as u64);
        checksum = mix(checksum, e.y as u32 as u64);
        checksum = mix(checksum, (e.vx + 8) as u32 as u64);
        checksum = mix(checksum, (e.vy + 8) as u32 as u64);
        checksum = mix(checksum, e.hp as u32 as u64);
        checksum = mix(checksum, e.score as u32 as u64);
        checksum = mix(checksum, e.team as u64);
    }
    mix(checksum, grid.len() as u64)
}

fn run_command_pipeline() -> u64 {
    const COMMANDS: usize = 200_000;
    let mut rng = Rng::new(0xA5A5_C3C3_5A5A_1234);
    let mut state: HashMap<String, i32> = HashMap::with_capacity(256);
    let mut checksum = 0xCBF2_9CE4_8422_2325u64;

    for _ in 0..COMMANDS {
        let r = rng.next();
        let op = (r & 3) as u32;
        let key_id = ((r >> 8) & 255) as u32;
        let value = ((r >> 16) % 10_000) as i32 + 1;

        let mut line = String::new();
        line.push_str(match op {
            0 => "SET ",
            1 => "ADD ",
            2 => "DEL ",
            _ => "GET ",
        });
        line.push('k');
        line.push_str(&key_id.to_string());
        if op <= 1 {
            line.push(' ');
            line.push_str(&value.to_string());
        }
        let tokens: Vec<&str> = line.split(' ').collect();
        let command = tokens[0];
        let key = tokens[1];
        if command == "SET" {
            if let Ok(parsed) = tokens[2].parse::<i32>() {
                state.insert(key.to_string(), parsed);
            }
        } else if command == "ADD" {
            if let Ok(parsed) = tokens[2].parse::<i32>() {
                let slot = state.entry(key.to_string()).or_insert(0);
                *slot = (*slot).wrapping_add(parsed);
            }
        } else if command == "DEL" {
            state.remove(key);
        } else {
            let result = state.get(key).copied().unwrap_or(0) as u32;
            checksum = mix(checksum, result as u64);
        }
    }

    for k in 0..256u32 {
        let key = format!("k{}", k);
        let result = state.get(&key).copied().unwrap_or(0) as u32;
        checksum = mix(checksum, result as u64);
    }
    mix(checksum, state.len() as u64)
}

fn run_vector_churn() -> u64 {
    let mut rng = Rng::new(0xDEAD_BEEF_CAFE_BABE);
    let mut checksum = 0xCBF2_9CE4_8422_2325u64;
    for round in 0..96usize {
        let mut values: Vec<i32> = Vec::new();
        for i in 0..8192usize {
            values.push(((i * 131 + round * 17) & 65535) as i32);
        }
        for i in 0..128usize {
            let pos = (rng.next() % values.len() as u64) as usize;
            values.insert(pos, ((i * 7 + round) & 255) as i32);
        }
        for _ in 0..128usize {
            let pos = (rng.next() % values.len() as u64) as usize;
            values.remove(pos);
        }
        let mut local_sum = 0i32;
        let mut i = 0usize;
        while i < values.len() {
            local_sum = local_sum.wrapping_add(values[i].wrapping_mul(3));
            i += 17;
        }
        checksum = mix(checksum, local_sum as u32 as u64);
        checksum = mix(checksum, values.len() as u64);
    }
    checksum
}

fn run_map_churn() -> u64 {
    let mut rng = Rng::new(0x0F1E_2D3C_4B5A_6978);
    let mut checksum = 0xCBF2_9CE4_8422_2325u64;
    for round in 0..64usize {
        let mut map: HashMap<u64, i32> = HashMap::new();
        for i in 0..4096usize {
            let key = (i as u64)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15)
                ^ (round as u64).wrapping_mul(0xD1B5_4A32_D192_ED03);
            map.insert(key, (i + round) as i32);
        }
        for i in 0..4096usize {
            let key = (i as u64)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15)
                ^ (round as u64).wrapping_mul(0xD1B5_4A32_D192_ED03);
            if let Some(value) = map.get_mut(&key) {
                *value += 1;
            }
        }
        for i in (0..4096usize).step_by(4) {
            let key = (i as u64)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15)
                ^ (round as u64).wrapping_mul(0xD1B5_4A32_D192_ED03);
            map.remove(&key);
        }
        for i in (0..4096usize).step_by(4) {
            let key = (i as u64)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15)
                ^ (round as u64).wrapping_mul(0xD1B5_4A32_D192_ED03);
            map.insert(key, (i * 2 + round) as i32);
        }
        for i in (0..4096usize).step_by(2) {
            let key = (i as u64)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15)
                ^ (round as u64).wrapping_mul(0xD1B5_4A32_D192_ED03);
            let value = map.get(&key).copied().unwrap_or(0) as u32;
            checksum = mix(checksum, value as u64);
        }
        checksum = mix(checksum, map.len() as u64);
        let _ = rng.next();
    }
    checksum
}

fn bench<F: FnMut() -> u64>(name: &str, ops: u64, trials: usize, mut workload: F) {
    let _ = workload();
    let mut samples: Vec<f64> = Vec::with_capacity(trials);
    let mut checksum = 0u64;
    for index in 0..trials {
        let start = Instant::now();
        let result = workload();
        let elapsed = start.elapsed().as_nanos() as f64;
        if index == 0 {
            checksum = result;
        } else if result != checksum {
            eprintln!("STRESS_BENCH_ERROR label={} workload={} checksum_mismatch", LABEL, name);
            std::process::exit(3);
        }
        samples.push(elapsed);
    }
    samples.sort_by(|a, b| a.partial_cmp(b).unwrap());
    let best = samples[0];
    let median = samples[trials / 2];
    let ops_f = ops as f64;
    println!(
        "STRESS_BENCH label={} workload={} ops={} trials={} best_ns={:.3} median_ns={:.3} best_ns_op={:.4} median_ns_op={:.4} median_mops={:.3} checksum=0x{:016x}",
        LABEL, name, ops, trials, best, median, best / ops_f, median / ops_f,
        ops_f / median * 1000.0, checksum
    );
}

fn main() {
    let trials = std::env::args()
        .nth(1)
        .and_then(|value| value.parse::<usize>().ok())
        .unwrap_or(7)
        .clamp(1, 15);
    println!("STRESS_BENCH_START label={} trials={} workloads=4", LABEL, trials);
    bench("entity_sim", 2_048_000, trials, run_entity_sim);
    bench("command_parse", 200_000, trials, run_command_pipeline);
    bench("vector_churn", 811_008, trials, run_vector_churn);
    bench("map_churn", 786_432, trials, run_map_churn);
}
