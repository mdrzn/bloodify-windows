// @shader name("Tunnel")
// @about("A flight through a tunnel without an end. Every kick is a wave of light that runs ahead through its lamps; louder music flies faster, and each part of the song has lamps of its own.")
struct Params {
  // @color default(var(--cover-1, #ff2a3c)) label("Lamps")
  one: vec3f,
  // @color default(var(--cover-2, #5a7dff)) label("Other lamps")
  two: vec3f,
  // @range(0.3, 2) step(0.05) default(1) label("Speed")
  speed: f32,
  // @range(0, 2) step(0.05) default(1) label("Curves")
  curve: f32,
  // @range(0, 2) step(0.05) default(1) label("Glow")
  bloom: f32,
  // @range(0, 1) step(0.05) default(0.5) label("Concrete")
  wall: f32,
  // @range(0, 1) step(0.05) default(0.5) label("Softness")
  soft: f32,
  // @range(0, 1) step(0.05) default(0.6) label("Grain")
  film: f32,
}

const GAP = 2.6;
const FLOOR = 0.62;

fn since(signal: f32) -> f32 { return -0.5 * log(max(signal, 0.000001)); }

// The middle of the tunnel at depth `z`.
fn middle(z: f32) -> vec2f {
  return params.curve * vec2f(1.35 * sin(z * 0.047) + 0.55 * sin(z * 0.113 + 1.0), 0.62 * sin(z * 0.061 + 2.0));
}

// Vivid, and never darker than a lamp may be.
fn lamp(c: vec3f) -> vec3f {
  let l = srgb_to_linear(c);
  let top = max(max(l.x, l.y), max(l.z, 0.02));
  let v = l / top;
  let low = min(min(v.x, v.y), v.z);
  return max(mix(vec3f(low), v, 1.25), vec3f(0.012));
}

// Follows a ray to the wall or the floor, in `most` steps. Answers how far, and 1 for the floor. With `sunk` over 0 the floor
// is that much lower: a mirrored look starts on it, and would get stuck there.
fn reach(from_: vec3f, way: vec3f, sunk: f32, most: i32) -> vec2f {
  var t = 0.02;
  var ground = 0.0;
  for (var i = 0; i < 34; i++) {
    let q = from_ + way * t;
    let c = q.xy - middle(q.z);
    let wall = 1.0 - length(c);
    let low = c.y + FLOOR + sunk;
    let d = min(wall, low);
    ground = select(0.0, 1.0, low < wall);
    if (i >= most || d < 0.0012 * t + 0.0004 || t > 62.0) { break; }
    t += d * 0.96;
  }
  return vec2f(t, ground);
}

// A line `half_` wide to each side, as sharp as pixels of the size `foot` can show it; thinner than one, it is dimmer.
fn drawn(away: f32, half_: f32, foot: f32) -> f32 {
  let f = max(foot, 0.0005);
  let hard = clamp((half_ + 0.5 * f - abs(away)) / f, 0.0, 1.0) * min(2.0 * half_ / f, 1.0);
  let w = max(half_ * 1.15, f * 0.75);
  return mix(hard, exp(-pow(away / w, 2.0)) * half_ * 1.15 / w, params.soft);
}

// The light at a place on the wall. Where no lamp is near it is black.
fn wall_light(q: vec3f, eye: f32, foot: f32, kind: i32, a: vec3f, b: vec3f, mirrored: bool) -> vec3f {
  let c = q.xy - middle(q.z);
  let ang = atan2(c.x, c.y);
  let far = max(q.z - eye, 0.0);
  var z = q.z;
  if (kind == 2) { z += ang / TAU * GAP; }
  let n = floor(z / GAP + 0.5);
  let dz = z - n * GAP;
  // A wave that left here a moment ago is that far ahead now.
  let ago = min(far / 26.0, 2.6);
  let beat = past(0.03, ago);
  let hit = clamp((beat - past(0.03, ago + 0.12)) * 3.6, 0.0, 1.0);
  var on = 0.10 + 0.55 * beat * beat + 1.9 * hit + 0.8 * sound.drop;
  on *= sound.alive * 0.92 + 0.08;
  let ink = select(a, b, i32(abs(n)) % 4 == 3);
  var line = 0.0;
  // How far the lamp is, for its shine.
  var off = abs(dz);
  if (kind == 3) {
    // Tubes along the way, in pieces.
    let side = abs(abs(ang) - 0.88);
    line = drawn(side, 0.016, foot * 0.6) * clamp((1.05 - abs(dz)) / max(foot, 0.01) + 0.5, 0.0, 1.0);
    off = length(vec2f(side, max(abs(dz) - 1.05, 0.0)));
  } else {
    line = drawn(dz, 0.026, foot);
    if (kind == 1) {
      // Pieces of a ring, somewhere else each time.
      let mid = (hash11(n * 0.371 + 2.0) - 0.5) * 4.2;
      let past_ = max(abs(fract((ang - mid) / TAU + 0.5) - 0.5) * TAU - 0.92, 0.0);
      line *= clamp(1.0 - past_ / max(foot, 0.01), 0.0, 1.0);
      off = length(vec2f(dz, past_));
    }
  }
  // Pixels wider than the shine see their share of it.
  var shine = (0.50 * exp(-off * 28.0) + 0.040 * exp(-off * 9.0)) / (1.0 + foot * 9.0);
  shine += params.soft * 0.10 * exp(-off * 7.0) / (1.0 + foot * 6.0);
  // Concrete: rings of it with seams, stains and pores, seen only where a lamp is near. In the wet floor it is too faint.
  let lit = params.wall * (0.075 * exp(-off * 2.6) + 0.006);
  if (lit * on > 0.0015 && !mirrored) {
    var rough = 0.0;
    if (foot < 0.16) { rough = 0.55 * gnoise(vec2f(ang * 5.0, q.z * 2.3)); }
    if (foot < 0.09) { rough += 0.55 * gnoise(vec2f(ang * 24.0, q.z * 11.0)) * smoothstep(0.09, 0.01, foot); }
    let seam = smoothstep(0.022 + foot, 0.0, abs(abs(dz) - GAP * 0.5)) + 0.6 * smoothstep(0.014 + foot, 0.0, abs(fract(ang / TAU * 8.0 + 0.5 * f32(i32(abs(n)) % 2)) - 0.5) * TAU / 8.0);
    shine += lit * max(1.0 + 1.5 * rough, 0.0) * (1.0 - 0.75 * min(seam, 1.0));
  }
  var col = (ink * 5.5 + vec3f(1.6) * on) * line * on + ink * shine * on * params.bloom;
  // Two thin lines that lead the way.
  let rail = abs(abs(ang) - 1.93);
  col += mix(b, vec3f(1.0), 0.25) * (drawn(rail, 0.006, foot * 0.6) + 0.03 * exp(-rail * 40.0) * params.bloom) * (0.35 + 1.4 * past(0.5, ago * 0.8));
  return col * exp(-far * 0.022);
}

fn shade(uv: vec2f, px: vec2f) -> vec4f {
  let p = aspect_uv(px);
  let dot_ = 1.0 / min(frame.resolution.x, frame.resolution.y);
  let kick = since(sound.kick);
  let part = i32(sound.part + 0.5);

  // The flight: runs with the loudness, and each kick gives a push.
  let push = sound.kicks - exp(-kick * 5.0);
  let eye_z = (sound.flow * 6.5 + frame.time * 1.6 + push * 0.55) * params.speed;
  let at = middle(eye_z);
  let ahead = middle(eye_z + 5.0) - at;
  let look = normalize(vec3f(ahead * 0.85, 5.0));
  let lean = -ahead.x * 0.055 + 0.02 * sin(frame.time * 0.31);
  let q = rot2(p, lean);
  let right = normalize(vec3f(look.z, 0.0, -look.x));
  let up = cross(look, right);
  let zoom = 0.80 - 0.05 * exp(-kick * 7.0) * sound.alive - 0.07 * sound.drop;
  let way = normalize(look * zoom + right * q.x + up * q.y);
  let from_ = vec3f(at + vec2f(0.0, -0.06), eye_z);

  let kind = ((part % 4) + 4) % 4;
  let a = lamp(select(params.one, params.two, part % 2 != 0));
  let b = lamp(select(params.two, params.one, part % 2 != 0));

  let r = reach(from_, way, 0.0, 34);
  var hit = from_ + way * r.x;
  let c = hit.xy - middle(hit.z);
  // How long a pixel is on the wall there.
  let slope = max(length(way.xy - (middle(hit.z + 0.1) - middle(hit.z)) * 10.0 * way.z), 0.03);
  let foot = r.x * dot_ * 1.25 / slope;
  var col = vec3f(0.0);
  if (r.y < 0.5) {
    col = wall_light(hit, eye_z, foot, kind, a, b, false);
  } else {
    // A wet floor: it shows the lamps once more, with slow ripples in it. It rises and falls with the tunnel, and so does
    // what it mirrors.
    let calm = 1.0 / (1.0 + r.x * 0.16);
    let ripple = vec2f(sin(hit.z * 4.1 + 2.0 * sin(hit.x * 3.3)) + 0.6 * sin(hit.z * 9.7 - hit.x * 5.0 + 1.0),
      sin(hit.x * 7.0 + 1.5 * sin(hit.z * 2.3)) + 0.5 * sin(hit.z * 6.3 + 2.0)) * vec2f(0.0060, 0.0085) * calm;
    let tilt = params.curve * 0.03782 * cos(hit.z * 0.061 + 2.0);
    let flat_ = normalize(vec3f(ripple.x, 1.0, ripple.y - tilt));
    let back = reflect(way, flat_);
    let s = reach(hit, back, 1.0, 18);
    let there = hit + back * s.x;
    let shine = pow(1.0 - clamp(back.y, 0.0, 1.0), 3.0);
    let wet = 0.72 + 0.28 * sin(hit.x * 1.3 + 1.7 * sin(hit.z * 0.43));
    // What lies under the floor is not mirrored.
    let over = there.y - middle(there.z).y + FLOOR;
    let clear_ = mix(1.0, smoothstep(-0.02, 0.12, over), smoothstep(0.8, 3.5, s.x));
    col = wall_light(there, eye_z, (r.x + s.x) * dot_ * 1.4 / slope, kind, a, b, true) * mix(0.10, 0.62, shine) * wet * clear_;
  }
  col = vec3f(1.0) - exp(-col * 1.35);
  let far = length((uv - 0.5) * vec2f(1.0, 0.85));
  col *= 1.0 - 0.35 * smoothstep(0.32, 0.72, far);
  let done = linear_to_srgb(col);
  // The grain of film: in the light, hardly in the dark.
  let g = grain(px, 0.10) * params.film * (0.10 + 0.9 * smoothstep(0.0, 0.35, luma(done))) * (1.0 - 0.6 * smoothstep(0.6, 1.0, luma(done)));
  return vec4f(clamp(done + g, vec3f(0.0), vec3f(1.0)), 1.0);
}
