/* mp3-kit.js — mini-project 3 (encoder + servo): page-local helper shared by lessons/mp3/ and lessons/mp3-review/.
   Not part of the site kit. Load with `defer` after ../../assets/kit.js (window.Kit); pages call MpKit.* in study:ready.

   What is here
     MpKit.part.ky040 / sg90 / buzzer   drawings of the three modules the site kit does not have (1 unit = 0.1 mm, like Kit)
     MpKit.benchA(svg, {nets})          the bench for the three encoder tasks (encoder, servo, buzzer key, relay key)
     MpKit.benchB(svg, {nets})          the bench of the class mini-project (LDR divider → servo)
     MpKit.fw.*                         the firmware of esp32-s3-encoder-servo as small JS models: the same quadrature table,
                                        the same step cycle, PIN rules and calculator stages, printing the same bytes (with \b)
     MpKit.Term                         a tiny terminal: honours \b and \n like `pio device monitor`, can show raw bytes

   Bench pin map (course-wide): KY-040 CLK GPIO5, DT GPIO6, SW GPIO7 (module + on 3V3; SW needs the internal pull-up);
   SG90 signal GPIO14, power from the MB-102 5 V rail, common GND, 470 µF across the rail; passive buzzer through a
   2N2222 key on GPIO15 (base 1 kΩ); relay module through BC547B on GPIO2 (as esp32-s3-twilight-relay); LDR divider
   on GPIO9 (ADC1_CH8). The board sits at column 34: GPIO5/6/7 in 38/39/40, GPIO15 in 41, GPIO9 in 48, GPIO14 in 53,
   GPIO2 in 38 of the top header, GND in 55. Rails are split between columns 31 and 33 (the group's WB-102). */
(function () {
  'use strict';
  const NS = 'http://www.w3.org/2000/svg';
  const P = 25.4;
  const SANS = 'Arial, "Helvetica Neue", Helvetica, sans-serif';
  const clamp = (x, a, b) => Math.max(a, Math.min(b, x));
  function el(tag, a, parent) {
    const e = document.createElementNS(NS, tag);
    if (a) for (const k in a) if (a[k] != null && a[k] !== false) e.setAttribute(k, a[k]);
    if (parent) parent.appendChild(e);
    return e;
  }
  const rect = (p, x, y, w, h, fill, a = {}) => el('rect', Object.assign({ x, y, width: w, height: h, fill }, a), p);
  const circ = (p, cx, cy, r, fill, a = {}) => el('circle', Object.assign({ cx, cy, r, fill }, a), p);
  const path = (p, d, fill, a = {}) => el('path', Object.assign({ d, fill }, a), p);
  function text(p, x, y, s, o = {}) {
    const t = el('text', { x, y, fill: o.fill || '#fff', 'font-size': o.size || 12, 'font-family': SANS, 'font-weight': o.weight || 700,
      'text-anchor': o.anchor || 'middle', 'dominant-baseline': 'central', transform: o.rot ? `rotate(${o.rot} ${x} ${y})` : null }, p);
    t.textContent = s;
    return t;
  }

  /* ------------------------------------------------------------------ custom parts */
  // Same contract as Kit.part: <g class="kit-part kit-NAME" data-kit="NAME"> with a .kit-sh body, .pins in parent coords, .set(state).
  function shell(name, o, draw) {
    const g = el('g', { class: 'kit-part kit-' + name, 'data-kit': name });
    if (o.title) el('title', null, g).textContent = o.title;
    const sh = el('g', { class: 'kit-sh', filter: 'url(#kit-shadow)' }, g);
    const body = el('g', { transform: `translate(${o.x || 0} ${o.y || 0})` + (o.rot ? ` rotate(${o.rot})` : '') }, sh);
    const api = draw(body, o);
    const a = (o.rot || 0) * Math.PI / 180, c = Math.cos(a), s = Math.sin(a);
    g.pins = {};
    for (const k in api.pins) { const q = api.pins[k]; g.pins[k] = { x: (o.x || 0) + q.x * c - q.y * s, y: (o.y || 0) + q.x * s + q.y * c }; }
    g.pin = (n) => g.pins[n];
    g.state = Object.assign({}, api.init || {});
    g.set = (st = {}) => { Object.assign(g.state, st); if (api.set) api.set(g.state); return g; };
    g.set();
    if (o.parent) o.parent.appendChild(g);
    return g;
  }

  // KY-040 rotary encoder module, top view, header on the top edge. Origin = CLK pin tip; pins CLK, DT, SW, +, GND
  // left → right one pitch apart (as printed on the module). state: angle (deg of the knob), pressed.
  function ky040(o = {}) {
    return shell('ky040', o, (g) => {
      const cx = 2 * P, W = 190, top = 40;
      for (let k = 0; k < 5; k++) rect(g, k * P - 3, 0, 6, top + 6, '#d9b54a', { rx: 1.5 }); // gold pins
      rect(g, -P / 2 - 2, 18, 5 * P + 4, 24, '#1d1d1f', { rx: 3 });                           // black header strip
      rect(g, cx - W / 2, top, W, 265, '#1f4fa8', { rx: 10, stroke: '#173c80', 'stroke-width': 2 });
      ['CLK', 'DT', 'SW', '+', 'GND'].forEach((s, k) => text(g, k * P, top + 26, s, { size: s.length > 2 ? 11 : 15 }));
      circ(g, cx - 72, top + 238, 10, 'none', { stroke: '#d6dbe6', 'stroke-width': 3 });
      circ(g, cx + 72, top + 238, 10, 'none', { stroke: '#d6dbe6', 'stroke-width': 3 });
      rect(g, cx - 64, top + 66, 128, 128, '#b9bdc4', { rx: 6, stroke: '#7f848c', 'stroke-width': 2 }); // encoder can
      const knob = el('g', {}, g);
      circ(knob, cx, top + 130, 56, '#2b2b2e', { stroke: '#111', 'stroke-width': 2 });
      for (let k = 0; k < 18; k++) { const a = k * 20 * Math.PI / 180; path(knob, `M${cx + 50 * Math.cos(a)} ${top + 130 + 50 * Math.sin(a)}L${cx + 56 * Math.cos(a)} ${top + 130 + 56 * Math.sin(a)}`, 'none', { stroke: '#555', 'stroke-width': 3 }); }
      const mark = path(knob, `M${cx} ${top + 130}V${top + 84}`, 'none', { stroke: '#f2f2f2', 'stroke-width': 7, 'stroke-linecap': 'round' });
      const ring = circ(g, cx, top + 130, 62, 'none', { stroke: '#ffb000', 'stroke-width': 6, opacity: 0 });
      text(g, cx, top + 222, 'KY-040', { size: 13, fill: '#d6dbe6' });
      return {
        pins: { CLK: { x: 0, y: 0 }, DT: { x: P, y: 0 }, SW: { x: 2 * P, y: 0 }, '+': { x: 3 * P, y: 0 }, GND: { x: 4 * P, y: 0 } },
        init: { angle: 0, pressed: false },
        set(s) { knob.setAttribute('transform', `rotate(${s.angle} ${cx} ${top + 130})`); ring.setAttribute('opacity', s.pressed ? 1 : 0); mark.setAttribute('stroke', s.pressed ? '#ffb000' : '#f2f2f2'); },
      };
    });
  }

  // SG90 micro servo, top view: body 23 × 12,2 mm, tabs to 32 mm, output shaft near the left end, horn turns with
  // state.angle (0…180°, 90 = horn straight up). The cable ends in three pins at the bottom: orange (signal), red (+),
  // brown (GND) one pitch apart; origin = the orange pin.
  function sg90(o = {}) {
    return shell('sg90', o, (g) => {
      const bx = -90, by = -(o.cable || 298) - 122, sx = bx + 60, sy = by + 61;
      [['#f08a24', 0], ['#d8262c', P], ['#6b3e1f', 2 * P]].forEach(([c, x]) => path(g, `M${x} 0V-70Q${x} -150 ${bx + 230 - 12 + x / 3} ${by + 61}`, 'none', { stroke: c, 'stroke-width': 9, 'stroke-linecap': 'round' }));
      rect(g, -14, -40, 2 * P + 28, 40, '#1d1d1f', { rx: 3 });                                    // connector
      for (let k = 0; k < 3; k++) rect(g, k * P - 3, -8, 6, 12, '#d9b54a', { rx: 1 });
      rect(g, bx - 45, by + 40, 320, 42, '#2c64c9', { rx: 6 });                                    // tabs
      circ(g, bx - 25, by + 61, 10, '#f4f0e8'); circ(g, bx + 255, by + 61, 10, '#f4f0e8');
      rect(g, bx, by, 230, 122, '#3474e0', { rx: 8, stroke: '#1f4fa8', 'stroke-width': 2 });         // body
      text(g, bx + 150, by + 64, 'SG90', { size: 22, fill: '#e8f0ff' });
      circ(g, sx, sy, 34, '#e8e8e8', { stroke: '#9aa0a6', 'stroke-width': 2 });                     // gear dome
      const horn = el('g', {}, g);
      path(horn, `M${sx - 13} ${sy}L${sx - 7} ${sy - 150}A7 7 0 0 1 ${sx + 7} ${sy - 150}L${sx + 13} ${sy}A13 13 0 0 1 ${sx - 13} ${sy}Z`, '#f7f7f5', { stroke: '#b9b9b4', 'stroke-width': 2 });
      for (let k = 1; k <= 5; k++) circ(horn, sx, sy - 22 - k * 23, 3.5, '#b9b9b4');
      circ(g, sx, sy, 9, '#c9c9c4', { stroke: '#8a8a86', 'stroke-width': 2 });
      return {
        pins: { sig: { x: 0, y: 0 }, '+': { x: P, y: 0 }, GND: { x: 2 * P, y: 0 }, shaft: { x: sx, y: sy } },
        init: { angle: 90 },
        // 90° → horn up; 0° → horn to the right, 180° → to the left (as seen from above; real direction depends on the servo)
        set(s) { horn.setAttribute('transform', `rotate(${90 - s.angle} ${sx} ${sy})`); },
      };
    });
  }

  // Passive buzzer 12 mm, top view, two leads at the bottom: + (origin) and − one pitch right. state: on (sound waves).
  function buzzer(o = {}) {
    return shell('buzzer', o, (g) => {
      const cx = P / 2, cy = -150;
      path(g, `M0 0V${cy + 40}M${P} 0V${cy + 40}`, 'none', { stroke: '#a7abb1', 'stroke-width': 5 });
      circ(g, cx, cy, 60, '#1d1d1f', { stroke: '#000', 'stroke-width': 2 });
      circ(g, cx, cy, 44, '#2a2a2d');
      circ(g, cx, cy, 8, '#000');
      text(g, cx - 36, cy - 36, '+', { size: 18 });
      if (o.diode) {   // 1N4007 across the leads, band (cathode) on the + lead
        rect(g, -3, -62, P + 6, 16, '#c96a3a', { rx: 7, opacity: 0.85, stroke: '#7a3a1a', 'stroke-width': 1.5 });
        rect(g, 2, -62, 5, 16, '#222');
      }
      const waves = el('g', { opacity: 0 }, g);
      [72, 86].forEach((r) => path(waves, `M${cx + r * 0.7} ${cy - r * 0.7}A${r} ${r} 0 0 1 ${cx + r * 0.7} ${cy + r * 0.7}`, 'none', { stroke: '#ffb000', 'stroke-width': 6, 'stroke-linecap': 'round' }));
      return { pins: { '+': { x: 0, y: 0 }, '-': { x: P, y: 0 } }, init: { on: false }, set(s) { waves.setAttribute('opacity', s.on ? 1 : 0); } };
    });
  }

  /* ------------------------------------------------------------------ benches */
  const NETCOL = { 'net-3v3': 'n33', 'net-gnd': 'ngnd', 'net-sig': 'nsig', 'net-sig2': 'nsig2', 'net-sig3': 'nsig3', 'net-in': 'teach', 'net-5v': 'n5' };
  function base(svg, nets) {
    const K = window.Kit, KP = K.P;
    const bb = K.part('breadboard', { parent: svg, title: 'Макетка WB-102, шини розірвані між стовпчиками 31 і 33' });
    const H = (c, r) => bb.hole(c, r), A = (n) => bb.at(n), J = (c) => A('j' + c);
    const out = { K, KP, bb, H, A, J, wire: {} };
    out.mb = K.part('power-module', { parent: svg, ...bb.rail('top', '+', 1), title: 'Модуль живлення MB-102 на лівому краї: верхня перемичка 5 В, нижня OFF' }).set({ top: '5V', bottom: 'OFF' });
    out.strips = el('g', { class: 'kb-strips' }, svg);
    const p0 = H(34, 'i');
    out.esp = K.part('esp32s3', { parent: svg, x: p0.x, y: p0.y, rot: -90, title: 'Плата YD-ESP32-S3 у макетці з 34-го стовпчика: 3V3 у 34, GPIO5/6/7 у 38/39/40, GPIO15 у 41, GPIO9 у 48, GPIO14 у 53, GND у 55; GPIO2 — у 38 верхнього ряду' });
    out.strip = (net, cls, c, half) => {
      if (!nets) return;
      const a = H(c, half === 'top' ? 'a' : 'f');
      el('rect', { class: `kb-strip ${cls}`, 'data-net': net, x: a.x - 0.42 * KP, y: a.y - 0.42 * KP, width: 0.84 * KP, height: 4.84 * KP, rx: 8 }, out.strips);
    };
    out.rail = (net, cls, side, sgn, c1, c2) => {
      if (!nets) return;
      const a = bb.rail(side, sgn, c1), b = bb.rail(side, sgn, c2);
      el('rect', { class: `kb-strip ${cls}`, 'data-net': net, x: a.x - 0.42 * KP, y: a.y - 0.42 * KP, width: b.x - a.x + 0.84 * KP, height: 0.84 * KP, rx: 8 }, out.strips);
    };
    out.w = (pts, col, net, cls) => {
      const g = K.route(svg, pts, col);
      if (nets && net) { g.dataset.net = net; g.style.color = `var(--${NETCOL[cls]})`; }
      return g;
    };
    out.lane1 = J(1).y + KP * 0.9; out.lane2 = J(1).y + KP * 1.65;   // two flat lanes between row j and the bottom + rail
    out.laneTop = A('a1').y - KP * 0.65;                             // one lane between row a and the top − rail
    // power: 3V3 to the right half of the bottom + rail, GND of the board to the top − rail, both rails bridged across the gap
    out.wire.v33 = out.w([J(34), A('bottom+34')], 'orange', 'v33', 'net-3v3');
    out.wire.gnd = out.w([A('a55'), A('top-55')], 'black', 'gnd', 'net-gnd');
    out.wire.brT = out.w([A('top-31'), A('top-33')], 'black', 'gnd', 'net-gnd');
    out.wire.brB = out.w([A('bottom-31'), A('bottom-33')], 'black', 'gnd', 'net-gnd');
    out.wire.br5 = out.w([A('top+31'), A('top+33')], 'red', 'v5', 'net-5v');
    out.rail('v5', 'net-5v', 'top', '+', 3, 31); out.rail('v5', 'net-5v', 'top', '+', 33, 61);
    out.rail('gnd', 'net-gnd', 'top', '-', 3, 31); out.rail('gnd', 'net-gnd', 'top', '-', 33, 61);
    out.rail('gnd', 'net-gnd', 'bottom', '-', 3, 31); out.rail('gnd', 'net-gnd', 'bottom', '-', 33, 61);
    out.rail('v33', 'net-3v3', 'bottom', '+', 33, 61);
    out.strip('v33', 'net-3v3', 34); out.strip('gnd', 'net-gnd', 55, 'top');
    // servo above the right end: orange → top strip 56, red → top + rail at 57, brown → top − rail at 58; 470 µF on the rails at 45
    const sv = A('top+57');
    out.servo = sg90({ parent: svg, x: H(56, 'a').x, y: sv.y - KP * 2.6, title: 'Сервопривід SG90 над макеткою: помаранчевий дріт (сигнал) у a56, червоний на шину +5 В (57), коричневий на шину мінус (58)' });
    out.wire.sSig = out.w([out.servo.pin('sig'), A('a56')], 'orange', 'gpio14', 'net-sig3');
    out.wire.sPwr = out.w([out.servo.pin('+'), A('top+57')], 'red', 'v5', 'net-5v');
    out.wire.sGnd = out.w([out.servo.pin('GND'), A('top-58')], 'brown', 'gnd', 'net-gnd');
    // C1 and C2: two 100 µF cans side by side across the top rails (+ in +5 V, − in GND), 200 µF together
    out.caps = [39, 45].map((c, k) => K.part('cap-electrolytic', { parent: svg, ...A('top+' + c), rot: 90, uf: 100, volts: 16, leg: 6,
      title: `C${k + 1}: конденсатор 100 мкФ 16 В прямо в шинах біля серво: довга ніжка (плюс) у шині +5 В (${c}), смужка (мінус) у шині мінус` }));
    out.cap = out.caps[1];
    out.strip('gpio14', 'net-sig3', 56, 'top');
    const X = (c) => H(c, 'a').x;
    out.pills = () => {   // call last, so the tags sit on top of wires and parts
      const sh = out.servo.pin('shaft'), cTop = A('top+45');
      pill(svg, sh.x - 215, sh.y, 'M1 · SG90');
      pill(svg, X(39), cTop.y - KP * 1.5, 'C1'); pill(svg, X(45), cTop.y - KP * 1.5, 'C2');
      pill(svg, X(50), A('bottom-1').y + KP * 1.9, 'U1 · ESP32-S3');
    };
    out.X = X;
    return out;
  }
  // Reference label like on the schematic (R1, VT1, …): a rounded tag drawn on top of everything, outside part bodies.
  function pill(svg, x, y, txt) {
    const g = el('g', { class: 'kb-pill', 'aria-hidden': 'true' }, svg), W = 26 + 17 * [...txt].length;
    el('rect', { x: x - W / 2, y: y - 22, width: W, height: 44, rx: 10 }, g);
    el('text', { x, y: y + 2, 'text-anchor': 'middle', 'dominant-baseline': 'central' }, g).textContent = txt;
    return g;
  }
  function frame(svg, o, yTop, yBot) {
    const x0 = o.bb.rail('top', '+', 1).x - 230, x1 = o.bb.size.w + 150;   // room on the right for the labels
    svg.setAttribute('viewBox', `${x0.toFixed(0)} ${yTop.toFixed(0)} ${(x1 - x0).toFixed(0)} ${(yBot - yTop).toFixed(0)}`);
    svg.style.overflow = 'hidden';
  }

  // Bench A: the three encoder tasks. Bottom: KY-040 below the board on straight wires (38/39/40), its + and GND from the rails;
  // GPIO15 on a deep lane to column 61, then 1 kΩ across the trench to the 2N2222 base; GPIO14 on a short lane to 56 and up to
  // the servo strip. Top: relay key (BC547B, R3, R4) on the left with the relay module above; buzzer above the right end.
  function benchA(svg, { nets = false } = {}) {
    const o = base(svg, nets), { K, KP, H, A, J, w } = o;
    // encoder
    const ey = A('bottom-38').y + KP * 2.4;
    o.enc = ky040({ parent: svg, x: H(38, 'j').x, y: ey, title: 'Енкодер KY-040 під макеткою: CLK, DT, SW прямими дротами з j38, j39, j40; + з шини 3,3 В (41), GND з шини мінус (42)' });
    o.wire.clk = w([J(38), o.enc.pin('CLK')], 'yellow', 'gpio5', 'net-sig');
    o.wire.dt = w([J(39), o.enc.pin('DT')], 'green', 'gpio6', 'net-sig2');
    o.wire.sw = w([J(40), o.enc.pin('SW')], 'blue', 'gpio7', 'net-in');
    o.wire.ep = w([A('bottom+41'), o.enc.pin('+')], 'orange', 'v33', 'net-3v3');
    o.wire.eg = w([A('bottom-42'), o.enc.pin('GND')], 'black', 'gnd', 'net-gnd');
    o.strip('gpio5', 'net-sig', 38); o.strip('gpio6', 'net-sig2', 39); o.strip('gpio7', 'net-in', 40);
    // GPIO14 → servo strip
    o.wire.g14 = w([J(53), { x: J(53).x, y: o.lane1 }, { x: J(56).x, y: o.lane1 }, H(56, 'e')], 'orange', 'gpio14', 'net-sig3');
    o.strip('gpio14', 'net-sig3', 53);
    // GPIO15 → 1 kΩ → 2N2222 (E-B-C at d60/d61/d62) → buzzer − ; buzzer + on the 5 V rail
    o.wire.g15 = w([J(41), { x: J(41).x, y: o.lane2 }, { x: J(61).x, y: o.lane2 }, J(61)], 'purple', 'gpio15', 'net-sig2');
    o.strip('gpio15', 'net-sig2', 41); o.strip('gpio15', 'net-sig2', 61);
    o.rbz = K.part('resistor', { parent: svg, ohms: 1000, span: 3, ...H(61, 'f'), rot: -90, title: 'Резистор бази 1 кОм через канавку: f61 → e61' });
    o.qbz = K.part('npn', { parent: svg, model: '2N2222', leg: 12, legLabels: false, ...H(60, 'd'), title: 'Транзистор 2N2222 плоским боком до вас: E d60, B d61, C d62' });
    o.wire.qe = w([A('a60'), A('top-60')], 'black', 'gnd', 'net-gnd');
    const bz = A('top+61');
    o.buz = buzzer({ parent: svg, diode: true, x: bz.x, y: bz.y - KP * 2.6, title: 'Пасивний зумер над макеткою: плюс на шину +5 В (61), мінус на колектор 2N2222 (a62); діод 1N4148 припаяний паралельно виводам, смужка до плюса' });
    o.wire.bp = w([o.buz.pin('+'), A('top+61')], 'red', 'v5', 'net-5v');
    o.wire.bm = w([o.buz.pin('-'), A('a62')], 'grey', null, null);
    // relay key: relay module above (VCC top+15, GND top−16, IN a17), BC547B C17 B18 E19 (row e, so its body stays clear of R3/R4 in row b), R4 b13–b17 + a13 → top+13,
    // R3 b18–b22, GPIO2 from a38 on the lane above row a to a22
    const rm = A('top+15');
    o.relay = K.part('relay-module', { parent: svg, x: rm.x, y: rm.y - KP * 2.6, rot: -90, title: 'Модуль реле 5 В над макеткою: VCC на шину +5 В (15), GND на шину мінус (16), IN на колектор BC547B (a17)' });
    o.wire.rv = w([o.relay.pin('VCC'), A('top+15')], 'red', 'v5', 'net-5v');
    o.wire.rg = w([o.relay.pin('GND'), A('top-16')], 'black', 'gnd', 'net-gnd');
    o.wire.ri = w([o.relay.pin('IN'), A('a17')], 'green', null, null);
    o.qrl = K.part('npn', { parent: svg, model: 'BC547B', leg: 12, legLabels: false, ...H(17, 'e'), title: 'Транзистор BC547B плоским боком до вас: C e17, B e18, E e19' });
    o.r4 = K.part('resistor', { parent: svg, ohms: 10000, ...H(13, 'b'), title: 'R4 10 кОм від колектора до 5 В: b13 → b17' });
    o.r3 = K.part('resistor', { parent: svg, ohms: 10000, ...H(18, 'b'), title: 'R3 10 кОм у базу: b18 → b22' });
    o.wire.r4v = w([A('a13'), A('top+13')], 'red', 'v5', 'net-5v');
    o.wire.qre = w([A('a19'), A('top-19')], 'black', 'gnd', 'net-gnd');
    o.wire.g2 = w([A('a38'), { x: A('a38').x, y: o.laneTop }, { x: A('a22').x, y: o.laneTop }, A('a22')], 'blue', 'gpio2', 'net-sig');
    o.strip('gpio2', 'net-sig', 38, 'top'); o.strip('gpio2', 'net-sig', 22, 'top');
    o.pills();
    const X = o.X, Y = (r) => H(1, r).y, bp = o.buz.pin('+'), rv = o.relay.pin('VCC'), ec = o.enc.pin('CLK');
    pill(svg, X(13.9), Y('d'), 'R4'); pill(svg, X(24.6), Y('b'), 'R3'); pill(svg, X(21.8), Y('d'), 'VT2');
    pill(svg, rv.x + KP * 10.5, rv.y - KP * 7, 'K1 · реле');
    pill(svg, X(66.2), Y('b'), 'VT1'); pill(svg, X(66.2), Y('g'), 'R1');
    pill(svg, bp.x + KP * 4.8, bp.y - 150, 'BZ1'); pill(svg, bp.x + KP * 4.8, bp.y - 54, 'VD1');
    pill(svg, ec.x + KP * 11.5, ec.y + KP * 4, 'ENC1 · KY-040');
    frame(svg, o, o.servo.pin('shaft').y - 230, ey + 340);
    return o;
  }

  // Bench B: the class mini-project. GPIO9 on the deep lane to column 59: LDR g59–g60 (60 → 3V3), 10 кОм h59–h61 (61 → GND);
  // GPIO14 on the short lane to 56 and up to the servo strip.
  function benchB(svg, { nets = false } = {}) {
    const o = base(svg, nets), { K, H, A, J, w } = o;
    o.wire.g14 = w([J(53), { x: J(53).x, y: o.lane1 }, { x: J(56).x, y: o.lane1 }, H(56, 'e')], 'orange', 'gpio14', 'net-sig3');
    o.wire.g9 = w([J(48), { x: J(48).x, y: o.lane2 }, { x: J(59).x, y: o.lane2 }, J(59)], 'yellow', 'gpio9', 'net-sig');
    o.ldr = K.part('ldr', { parent: svg, leg: 46, ...H(59, 'g'), title: 'Фоторезистор: g59 (до GPIO9) і g60 (до 3,3 В)' });
    o.rd = K.part('resistor', { parent: svg, ohms: 10000, span: 2, ...H(59, 'h'), title: 'Резистор дільника 10 кОм: h59 → h61' });
    o.wire.lv = w([J(60), A('bottom+60')], 'orange', 'v33', 'net-3v3');
    o.wire.lg = w([J(61), A('bottom-61')], 'black', 'gnd', 'net-gnd');
    o.strip('gpio9', 'net-sig', 48); o.strip('gpio9', 'net-sig', 59); o.strip('gpio14', 'net-sig3', 53);
    o.pills();
    pill(svg, o.X(66.4), H(1, 'f').y, 'LDR'); pill(svg, o.X(67.2), H(1, 'h').y, '10 кОм');
    frame(svg, o, o.servo.pin('shaft').y - 230, A('bottom-1').y + 120);
    return o;
  }

  /* ------------------------------------------------------------------ firmware models (same rules and text as the C/Rust code) */
  // Quadrature table of lesson 3.6: index (old << 2) | new, state = (CLK << 1) | DT. +1 = clockwise step.
  const QDEC = [0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0];
  const CW = [1, 0, 2, 3], CCW = [2, 0, 1, 3];   // the states one detent passes through, from rest 11 = 3
  function decoder() {
    const d = { last: 3, acc: 0, log: [] };
    d.feed = (now) => {  // → { idx, delta, acc, step }
      if (now === d.last) return { idx: null, delta: 0, acc: d.acc, step: 0 };
      const idx = (d.last << 2) | now, delta = QDEC[idx];
      d.acc += delta; d.last = now;
      let step = 0;
      if (now === 3) { step = d.acc >= 2 ? 1 : d.acc <= -2 ? -1 : 0; const a = d.acc; d.acc = 0; return { idx, delta, acc: a, step }; }
      return { idx, delta, acc: d.acc, step };
    };
    return d;
  }

  const fw = {};
  // servo task: angle 0…180, step 8 → 4 → 2 → 1 → 8, long press → 90
  fw.servo = () => {
    const m = { angle: 90, step: 8, beep: 0, state: 's8' };
    m.banner = () => 'Серво з енкодером: клацання = крок, кнопка = крок навпіл (8-4-2-1), довго = центр\nКут  90°, крок 8°\n';
    m.tick = (dir) => {
      const next = clamp(m.angle + dir * m.step, 0, 180);
      if (next === m.angle) { m.beep = 60; return `Край ${m.angle}°: далі не можна\n`; }
      m.angle = next; return `Кут ${String(m.angle).padStart(3)}°, крок ${m.step}°\n`;
    };
    m.press = () => { m.step = m.step > 1 ? m.step / 2 : 8; m.state = 's' + m.step; return `Крок ${m.step}°\n`; };
    m.long = () => { m.angle = 90; return 'Центр: кут  90°\n'; };
    return m;
  };
  // safe task: PIN "2580", 3 tries, a reset with digits entered is a try, success → servo 90° + relay
  fw.safe = (secret = '2580') => {
    const N = secret.length, MAX = 3;
    const m = { tries: 0, pos: 0, dir: 0, code: [], open: false, locked: false, angle: 0, relay: false, beep: 0, melody: null, state: 'idle' };
    const prompt = () => { m.pos = 0; m.code = []; m.state = 'idle'; return `Спроба ${m.tries + 1}/${MAX}: `; };
    m.banner = () => `Сейф: PIN з ${N} цифр. Крутіть — цифра росте, інший бік — наступна цифра, кнопка — скинути\n` + prompt();
    const failed = (why) => {
      m.tries++;
      let s = ` — ${why}\n`;
      if (m.tries < MAX) return s + prompt();
      m.locked = true; m.state = 'alarm'; m.melody = 'alarm';
      return s + 'Спроби вичерпано. ТРИВОГА! Блок до перезавантаження (кнопка RST)\n';
    };
    m.tick = (d) => {
      if (m.open || m.locked) return '';
      if (m.pos === 0 || d !== m.dir) {
        if (m.pos === N) {
          if (m.code.join('') === secret) {
            m.open = true; m.angle = 90; m.relay = true; m.state = 'open'; m.melody = 'ok';
            return ' — ВІДЧИНЕНО\nЗамок 90°, реле увімкнене. Кнопка — зачинити\n';
          }
          return failed('невірно');
        }
        m.dir = d; m.code[m.pos++] = 0; m.state = 'digit'; return '0';
      }
      m.code[m.pos - 1] = (m.code[m.pos - 1] + 1) % 10;
      return '\b' + m.code[m.pos - 1];
    };
    m.press = () => {
      if (m.locked) return '';
      if (m.open) { m.open = false; m.angle = 0; m.relay = false; m.tries = 0; return 'Зачинено\n' + prompt(); }
      if (m.pos > 0) return failed('скинуто');
      return '';
    };
    m.long = () => '';
    return m;
  };
  // calculator: stage 0 first number, 1 operation, 2 second number; fast clicks (< 40 ms) step by 10
  fw.calc = () => {
    const OPS = ['+ ', '- ', '× ', '÷ '];
    const m = { stage: 0, a: 0, op: 0, b: 0, shown: 0, state: 'a' };
    const redraw = (shown, text, width) => '\b'.repeat(shown) + text + (width < shown ? ' '.repeat(shown - width) + '\b'.repeat(shown - width) : '');
    m.banner = () => 'Калькулятор: енкодер — число або дія, кнопка — далі. Швидке обертання — крок 10\n';
    m.tick = (d, fast = false) => {
      if (m.stage === 1) { m.op = (m.op + d + 4) % 4; const s = redraw(m.shown, OPS[m.op], 2); m.shown = 2; return s; }
      const k = m.stage === 0 ? 'a' : 'b';
      m[k] = clamp(m[k] + d * (fast ? 10 : 1), 0, 9999);
      const t = String(m[k]); const s = redraw(m.shown, t, t.length); m.shown = t.length; return s;
    };
    const result = () => {
      const { a, op, b } = m;
      if (op === 0) return String(a + b);
      if (op === 1) return String(a - b);
      if (op === 2) return String(a * b);
      if (b === 0) return 'помилка: ділення на 0';
      if (a % b === 0) return String(a / b);
      const x = Math.floor((a * 100 + Math.floor(b / 2)) / b);
      return `${Math.floor(x / 100)}.${String(x % 100).padStart(2, '0')}`;
    };
    m.press = () => {
      let s = '';
      if (m.stage !== 1 && m.shown === 0) s += redraw(0, '0', 1);
      if (m.stage === 0) { s += ' ' + OPS[m.op]; m.shown = 2; m.stage = 1; m.state = 'op'; }
      else if (m.stage === 1) { m.shown = 0; m.stage = 2; m.state = 'b'; }
      else { s += ` = ${result()}\n`; m.a = m.b = m.op = 0; m.shown = 0; m.stage = 0; m.state = 'a'; }
      return s;
    };
    m.long = () => '';
    return m;
  };
  // class mini-project after the refactor: mV → SMA(8) → 10…170° → 500…2500 µs → 14-bit duty
  fw.ldr = () => {
    const m = { buf: [], n: 8, sma: true, angle: 90, us: 1500 };
    m.banner = () => 'Світло → серво: 50..3000 мВ → 10..170°, SMA з 8 вимірів\n';
    m.step = (mv) => {
      if (!m.buf.length) for (let k = 0; k < m.n; k++) m.buf.push(mv);
      m.buf.push(mv); m.buf.shift();
      const avg = m.sma ? Math.trunc(m.buf.reduce((s, v) => s + v, 0) / m.n) : mv;
      const x = clamp(avg, 50, 3000);
      m.angle = 10 + Math.trunc((x - 50) * 160 / 2950);
      m.us = 500 + Math.trunc(m.angle * 2000 / 180);
      return { mv, avg, angle: m.angle, us: m.us, duty: Math.trunc(m.us * 16384 / 20000) };
    };
    m.line = (r) => `U ${String(r.mv).padStart(4)} мВ  SMA ${String(r.avg).padStart(4)} мВ  кут ${String(r.angle).padStart(3)}°  імпульс ${String(r.us).padStart(4)} мкс\n`;
    return m;
  };

  /* ------------------------------------------------------------------ terminal */
  // Term(el): write(bytes) like a real terminal: '\n' new line, '\b' cursor one cell left (the cell is NOT erased),
  // any other character overwrites the cell under the cursor. raw = true shows the bytes instead (⌫ for \b, ↵ for \n).
  class Term {
    constructor(host, { rows = 12 } = {}) { this.host = host; this.rows = rows; this.lines = [[]]; this.col = 0; this.raw = ''; this.showRaw = false; this.paint(); }
    write(s) {
      for (const ch of s) {
        this.raw += ch;
        const L = this.lines[this.lines.length - 1];
        if (ch === '\n') { this.lines.push([]); this.col = 0; }
        else if (ch === '\b') this.col = Math.max(0, this.col - 1);
        else { L[this.col] = ch; this.col++; for (let k = 0; k < this.col; k++) if (L[k] == null) L[k] = ' '; }
      }
      if (this.lines.length > 200) this.lines.splice(0, this.lines.length - 200);
      if (this.raw.length > 4000) this.raw = this.raw.slice(-4000);
      this.paint();
    }
    clear() { this.lines = [[]]; this.col = 0; this.raw = ''; this.paint(); }
    paint() {
      const h = this.host; if (!h) return;
      if (this.showRaw) {
        h.textContent = this.raw.slice(-900).replace(/\x08/g, '⌫').replace(/\n/g, '↵\n');
      } else {
        const last = this.lines.slice(-this.rows);
        const esc = (c) => c.replace(/&/g, '&amp;').replace(/</g, '&lt;');
        h.innerHTML = last.map((L, i) => {
          if (i < last.length - 1) return esc(L.join(''));
          const t = L.join(''), c = this.col;
          return esc(t.slice(0, c)) + `<span class="cur">${esc(t[c] || ' ')}</span>` + esc(t.slice(c + 1));
        }).join('\n');
      }
      h.scrollTop = h.scrollHeight;
    }
  }

  window.MpKit = { P, part: { ky040, sg90, buzzer }, benchA, benchB, QDEC, CW, CCW, decoder, fw, Term };
})();
