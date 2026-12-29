// @shader name("Minimal")
// @crisp
// @about("The dot goes round once in four beats, small and pale until it has found them. The sphere is the last two seconds of sound, lows in the middle, and each line rides up it. When a new part of the song begins, the dot floods the page with its colour, and it stays until the next.")
struct Params {
  // @color default(var(--cover-dark, #f1ece2)) label("Paper")
  paper: vec3f,
  // @color default(var(--cover-1, #17171c)) label("Ink")
  ink: vec3f,
  // @color default(var(--cover-2, #ff4a26)) label("Accent")
  accent: vec3f,
  // @range(12, 64) step(1) default(40) label("Lines")
  lines: f32,
  // @range(0.5, 3) step(0.05) default(1) label("Thickness")
  thick: f32,
  // @range(0, 2) step(0.01) default(1) label("Height")
  height: f32,
}

// A hill at `x`, 0 in the middle and 1 at the end of its line, from the sound of `seconds` ago: how high it is, and how
// steep. A smooth curve through four neighbouring bands gives both at once, exactly, without corners.
fn hill(x: f32, open: f32, fall: f32, seconds: f32) -> vec2f {
  let far = sqrt(x * x + 0.0009);
  let bent = pow(far, 0.15);
  let band = 1.26 + far * bent * 54.2;
  let low = floor(band);
  let f = band - low;
  let a = past((low - 1.0) / 63.0, seconds); let b = past(low / 63.0, seconds);
  let c = past((low + 1.0) / 63.0, seconds); let d = past((low + 2.0) / 63.0, seconds);
  let g = 1.0 - f;
  let v = (a * g * g * g + b * (3.0 * f * f * f - 6.0 * f * f + 4.0) + c * (3.0 * g * g * g - 6.0 * g * g + 4.0) + d * f * f * f) / 6.0;
  let s = (-a * g * g + b * (3.0 * f * f - 4.0 * f) + c * (4.0 * g - 3.0 * g * g) + d * f * f) * 0.5;
  // Towards the ends it lies down.
  let high = v * v * (3.0 - 2.0 * v);
  return vec2f(high * fall, 6.0 * v * (1.0 - v) * s * 62.33 * bent * x / far * fall - high * 2.8 * x * fall / open);
}
// How far `p` is from the straight piece between the middle and `b`.
fn to_piece(p: vec2f, b: vec2f) -> f32 { return length(p - b * clamp(dot(p, b) / dot(b, b), 0.0, 1.0)); }

// An ink that can be read on this paper: if album colours come too near each other, it goes to black or white.
fn readable(ink: vec3f, paper: vec3f) -> vec3f {
  let a = srgb_to_oklab(ink).x;
  let b = srgb_to_oklab(paper).x;
  let end = select(vec3f(0.97), vec3f(0.06), b > 0.60);
  return mix(end, ink, smoothstep(0.25, 0.42, abs(a - b)));
}

fn shade(uv: vec2f, px: vec2f) -> vec4f {
  let p = aspect_uv(px);
  let short = min(frame.resolution.x, frame.resolution.y);
  let dot_ = 1.0 / short;
  // The pen: thin, but never under a pixel.
  let pen = max(0.00115 * params.thick, 0.62 * dot_);
  let t = frame.time;

  // Seconds since a drop. For a while after it the lines run out to the edges.
  let since = -1.1 * log(max(sound.drop, 0.0001));
  let open = smoothstep(0.0, 0.18, since) * (1.0 - smoothstep(1.7, 3.6, since)) * step(0.02, sound.drop);
  let breath = 0.004 * sin(t * 0.7);
  let round = (0.265 + 0.012 * sound.bass_slow + breath) * (1.0 - 0.30 * sound.build * sound.build) + 0.03 * open;
  let wide = 0.5 * frame.resolution.x / short;

  // The page turns with the song: at each new part the colour of the dot runs over it and stays, and the dot takes the
  // colour that was the paper. Hard changes run fast, soft ones flow, with an edge like water.
  let angle = sound.beats * PI * 0.5;
  let ring = round + 0.085;
  let seat = vec2f(sin(angle), cos(angle)) * ring;
  let turned = -1.4 * log(max(sound.turn, 0.0001));
  let takes = mix(2.6, 0.55, sound.force * sound.force);
  let part = clamp(turned / takes, 0.0, 1.0);
  let way = p - seat;
  var new_ = 1.0;
  // Only while it runs its edge is looked for.
  if (part < 1.0) {
    let far = length(way) + (0.07 * gnoise(way * 3.2 + t * 0.5) + 0.022 * gnoise(way * 7.0 - t * 0.7)) * (1.0 - sound.force) * smoothstep(0.0, 0.3, part);
    let run = 1.15 * length(frame.resolution) / short * part * part * (3.0 - 2.0 * part);
    new_ = smoothstep(run + dot_, run - dot_, far);
  }
  let odd = i32(sound.part + 0.5) % 2 == 1;
  let mine = select(1.0 - new_, new_, odd);
  let paper = mix(params.paper, params.accent, mine);
  let spot_ = select(params.accent, params.paper, odd);

  // The lines, front to back; what lies behind a hill is hidden.
  var ink_ = 0.0;
  // How much of what lies behind still shows: a hill hides it softly along its line, so that no step is seen there.
  var shows = 1.0;
  let n = floor(params.lines);
  let gap = 2.0 * round / n;
  let reach = 0.17 * params.height;
  // Every line is one moment of the sound. It keeps its shape and rides up the sphere, and the next one follows it.
  let each = 2.4 / n;
  let on = fract(sound.clock / each);
  let first = max(floor((p.y - reach + round) / gap - on), 0.0);
  let last_ = min(ceil((p.y + pen * 3.0 + round) / gap), n - 1.0);
  let soft = dot_ * 0.75;
  let step_ = pen + soft * 1.5;
  // Beside the sphere there is nothing to look for.
  let ends = select(last_, -1.0, open == 0.0 && abs(p.x) > round * 1.03);
  for (var i = first; i <= ends; i += 1.0) {
    let up = (i + on) / n;
    let y0 = -round + up * 2.0 * round;
    let half_ = mix(sqrt(max(round * round - y0 * y0, 0.0)), wide * 1.1, open);
    let x = p.x / half_;
    if (abs(x) > 1.02) { continue; }
    // The newest is in front, at the bottom.
    let ago = up * 2.4;
    let tall = reach * (1.0 - 0.45 * up) * min(half_ / round, 1.0);
    let above = p.y - y0;
    // Even its highest hill would be under here.
    let lies = max(1.0 - x * x, 0.0001);
    let fall = pow(lies, 1.4);
    if (above > tall * fall + pen * 3.0) { continue; }
    let here = hill(x, lies, fall, ago);
    let away = above - tall * here.x;
    let hides = smoothstep(-gap * 0.5 - dot_, -gap * 0.5 + dot_, above) * smoothstep(gap * 0.3, gap * 0.5, tall * here.x);
    // The nearest point of the curve, not the one straight below, so that a steep side is as thick as a flat one: it can
    // only lie in the two short pieces beside this place, and a look at them is only worth it where the curve comes near.
    let steep = tall * here.y / half_;
    var d = abs(away);
    if (d < pen + soft + step_ * (abs(steep) + 2.5)) {
      let q = vec2f(0.0, away);
      let left = vec2f(-step_, tall * (hill(x - step_ / half_, lies, fall, ago).x - here.x));
      let right_ = vec2f(step_, tall * (hill(x + step_ / half_, lies, fall, ago).x - here.x));
      d = min(to_piece(q, left), to_piece(q, right_));
    }
    if (d < pen + soft) {
      let end = smoothstep(1.0 + dot_, 1.0 - 2.0 * dot_ / max(half_, 0.05), abs(x));
      ink_ = max(ink_, smoothstep(pen + soft, pen - soft, d) * end * (1.0 - 0.45 * up) * min(min(up, 1.0 - up) * n, 1.0) * shows);
    }
    // Under this line, and over its foot: it hides what is behind.
    shows *= 1.0 - hides * smoothstep(-soft, soft, select(d, -d, away > 0.0));
    if (shows < 0.01) { break; }
  }

  // One hairline around it with sixteen marks, and the dot, which steps from beat to beat.
  let r = length(p);
  let calm = 1.0 - open;
  if (abs(r - ring) < 0.035) {
    let line = smoothstep(dot_ * 1.1, 0.0, abs(r - ring) - pen * 0.25) * 0.30;
    let turn = atan2(p.x, p.y) / TAU * 16.0;
    let mark = abs(fract(turn + 0.5) - 0.5) / 16.0 * TAU * r;
    let four = i32(round_to(turn) + 16.0) % 4 == 0;
    let long = select(0.007, 0.014, four);
    let tick = smoothstep(pen + dot_, pen - dot_, mark) * smoothstep(dot_, 0.0, abs(r - ring - long) - long) * select(0.4, 0.8, four);
    ink_ = max(ink_, max(line, tick) * calm);
  }

  // Far out, a second hairline: the waveform, very quiet, on both sides of the sphere.
  let beside = smoothstep(ring + 0.05, ring + 0.16, abs(p.x)) * calm;
  if (beside > 0.0 && abs(p.y) < 0.045) {
    let w = wave(clamp(p.x / (wide * 2.0) + 0.5, 0.0, 1.0)) * 0.035 * beside * sound.alive;
    ink_ = max(ink_, smoothstep(pen + dot_, pen - dot_, abs(p.y - w)) * beside * 0.55);
  }

  var col = paper;
  if (ink_ > 0.0) { col = mix(paper, mix(readable(params.ink, params.paper), readable(params.ink, params.accent), mine), ink_); }
  // Small and pale until it knows the beat. Round at any size: never smaller than five pixels, its edge as soft as one.
  let knows = smoothstep(0.1, 0.45, sound.sure);
  let size = max(mix(0.0075, 0.0105 + 0.009 * sound.beat * sound.alive, knows), 5.0 * dot_);
  col = mix(col, spot_, clamp((size - length(way)) / dot_ * 0.8 + 0.5, 0.0, 1.0) * mix(0.45, 1.0, knows));
  // Paper is never quite even.
  col += grain(px, 0.012) + 0.010 * gnoise(px / short * 3.0);
  return vec4f(clamp(col, vec3f(0.0), vec3f(1.0)), 1.0);
}

fn round_to(x: f32) -> f32 { return floor(x + 0.5); }
