/* LiveWall scene runtime (original code, MIT licensed).
 * Renders scene.json documents on a <canvas> using a 1920x1080 logical space
 * that is scaled to cover the monitor. Supports image, text, shape, particles
 * and clock layers, procedural animations, mouse parallax and click ripples.
 */
(function () {
  'use strict';

  var BASE_W = 1920;
  var BASE_H = 1080;
  var TAU = Math.PI * 2;

  var state = {
    scene: { background: '#0b1026', layers: [] },
    settings: {},
    paused: false,
    fps: 60,
    globalSpeed: 1,
    canvas: null,
    ctx: null,
    dpr: 1,
    vw: 1,
    vh: 1,
    time: 0,
    last: 0,
    frames: 0,
    ready: false,
    errors: [],
    images: {},
    imageErrors: {},
    particles: {},
    ripples: [],
    mouse: { x: 0, y: 0, tx: 0, ty: 0, active: false, lx: BASE_W / 2, ly: BASE_H / 2 },
    loads: 0
  };

  function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }
  function mod(a, n) { return ((a % n) + n) % n; }
  function deg(d) { return d * Math.PI / 180; }
  function pad2(n) { return n < 10 ? '0' + n : '' + n; }

  function resolveValue(v) {
    if (typeof v === 'string' && v.charAt(0) === '$') {
      var key = v.slice(1);
      if (Object.prototype.hasOwnProperty.call(state.settings, key)) return state.settings[key];
    }
    return v;
  }
  function num(v, def) {
    v = resolveValue(v);
    var n = Number(v);
    return Number.isFinite(n) ? n : def;
  }
  function col(v, def) {
    v = resolveValue(v);
    if (typeof v === 'string' && v.length && v.charAt(0) !== '$') return v;
    return def;
  }

  function rng(seed) {
    var a = (seed || 1) >>> 0;
    return function () {
      a |= 0; a = (a + 0x6D2B79F5) | 0;
      var t = Math.imul(a ^ (a >>> 15), 1 | a);
      t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }

  /* ------------------------------------------------------------ images */
  function ensureImages() {
    var layers = state.scene.layers || [];
    for (var i = 0; i < layers.length; i++) {
      var layer = layers[i];
      if (layer.type !== 'image' || !layer.src) continue;
      if (state.images[layer.src] || state.imageErrors[layer.src]) continue;
      (function (src) {
        var img = new Image();
        img.onload = function () { state.images[src] = img; };
        img.onerror = function () {
          state.imageErrors[src] = true;
          state.errors.push('image failed to load: ' + src);
        };
        img.src = src;
      })(layer.src);
    }
  }

  function drawImageFit(ctx, img, dx, dy, dw, dh, fit) {
    var iw = img.naturalWidth || img.width;
    var ih = img.naturalHeight || img.height;
    if (!iw || !ih || dw <= 0 || dh <= 0) return;
    if (fit === 'contain') {
      var sc = Math.min(dw / iw, dh / ih);
      var rw = iw * sc, rh = ih * sc;
      ctx.drawImage(img, dx + (dw - rw) / 2, dy + (dh - rh) / 2, rw, rh);
      return;
    }
    if (fit === 'cover') {
      var targetAspect = dw / dh;
      var srcAspect = iw / ih;
      var sw, sh, sx, sy;
      if (srcAspect > targetAspect) {
        sh = ih; sw = ih * targetAspect; sx = (iw - sw) / 2; sy = 0;
      } else {
        sw = iw; sh = iw / targetAspect; sx = 0; sy = (ih - sh) / 2;
      }
      ctx.drawImage(img, sx, sy, sw, sh, dx, dy, dw, dh);
      return;
    }
    ctx.drawImage(img, dx, dy, dw, dh);
  }

  /* ------------------------------------------------------------ particles */
  function buildParticles(layer) {
    var r = rng(Number(layer.seed) || 1);
    var count = Math.max(1, Math.min(2000, Math.round(Number(layer.count) || 80)));
    var w = Number(layer.width) || BASE_W;
    var h = Number(layer.height) || BASE_H;
    var speed = Number(layer.speed) || 0;
    var dir = Number(layer.direction);
    if (!Number.isFinite(dir)) dir = 90;
    var spread = Number(layer.spread);
    if (!Number.isFinite(spread)) spread = 360;
    var palette = (Array.isArray(layer.colors) && layer.colors.length ? layer.colors : [col(layer.color, '#ffffff')]).map(function (c) { return col(c, '#ffffff'); });
    var size = Number(layer.size);
    if (!Number.isFinite(size)) size = 3;
    var list = [];
    for (var i = 0; i < count; i++) {
      var ang = deg(dir + (r() - 0.5) * spread);
      var spd = speed * (0.45 + r() * 0.9);
      list.push({
        x0: r() * w,
        y0: r() * h,
        vx: Math.cos(ang) * spd,
        vy: Math.sin(ang) * spd,
        da: 0.3 + r() * 0.9,
        fx: 0.25 + r() * 0.7,
        ph: r() * TAU,
        tw: 0.6 + r() * 1.8,
        size: Math.max(0.2, size * (0.45 + r() * 0.85)),
        alpha: 0.5 + r() * 0.5,
        color: palette[Math.floor(r() * palette.length) % palette.length]
      });
    }
    return list;
  }

  function drawParticles(ctx, layer, t, opacity, pointer) {
    var ps = state.particles[layer.id];
    if (!ps) { ps = buildParticles(layer); state.particles[layer.id] = ps; }
    var w = num(layer.width, BASE_W);
    var h = num(layer.height, BASE_H);
    var left = num(layer.x, BASE_W / 2) - w / 2;
    var top = num(layer.y, BASE_H / 2) - h / 2;
    var drift = num(layer.drift, 20);
    var gravity = num(layer.gravity, 0);
    var blur = Math.max(0, num(layer.blur, 0));
    var twinkle = !!layer.twinkle;
    if (blur > 0) ctx.shadowBlur = blur;
    for (var i = 0; i < ps.length; i++) {
      var p = ps[i];
      var x = left + mod(p.x0 + p.vx * t + Math.cos(t * p.fx + p.ph) * drift * p.da, w);
      var y = top + mod(p.y0 + p.vy * t + 0.5 * gravity * t * t + Math.sin(t * p.fx * 0.8 + p.ph) * drift * 0.6 * p.da, h);
      if (pointer.active) {
        var dx = x - pointer.lx;
        var dy = y - pointer.ly;
        var d2 = dx * dx + dy * dy;
        if (d2 > 0.01 && d2 < 19000) {
          var d = Math.sqrt(d2);
          var push = (1 - d / 138) * 48;
          x += dx / d * push;
          y += dy / d * push;
        }
      }
      var a = p.alpha;
      if (twinkle) a *= 0.35 + 0.65 * (0.5 + 0.5 * Math.sin(t * p.tw + p.ph));
      ctx.globalAlpha = clamp(opacity * a, 0, 1);
      ctx.fillStyle = p.color;
      if (blur > 0) ctx.shadowColor = p.color;
      ctx.beginPath();
      ctx.arc(x, y, p.size, 0, TAU);
      ctx.fill();
    }
    if (blur > 0) { ctx.shadowBlur = 0; ctx.shadowColor = 'rgba(0,0,0,0)'; }
    ctx.globalAlpha = opacity;
  }

  /* ------------------------------------------------------------ time tokens */
  function formatTokens(text) {
    var d = new Date();
    var days = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
    var months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
    var h24 = d.getHours(), m = d.getMinutes(), s = d.getSeconds();
    var h12 = (h24 % 12) || 12;
    return text.replace(/\{(time|hm|seconds|date|weekday|year|ampm|hours|minutes)\}/g, function (_, k) {
      switch (k) {
        case 'time': return pad2(h12) + ':' + pad2(m) + ':' + pad2(s);
        case 'hm': return pad2(h12) + ':' + pad2(m);
        case 'seconds': return pad2(s);
        case 'date': return days[d.getDay()] + ', ' + months[d.getMonth()] + ' ' + d.getDate();
        case 'weekday': return days[d.getDay()];
        case 'year': return '' + d.getFullYear();
        case 'ampm': return h24 >= 12 ? 'PM' : 'AM';
        case 'hours': return pad2(h12);
        case 'minutes': return pad2(m);
      }
      return '';
    });
  }

  /* ------------------------------------------------------------ shapes */
  function roundedRectPath(ctx, x, y, w, h, r) {
    r = Math.max(0, Math.min(r, Math.abs(w) / 2, Math.abs(h) / 2));
    ctx.beginPath();
    ctx.moveTo(x + r, y);
    ctx.lineTo(x + w - r, y);
    ctx.quadraticCurveTo(x + w, y, x + w, y + r);
    ctx.lineTo(x + w, y + h - r);
    ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
    ctx.lineTo(x + r, y + h);
    ctx.quadraticCurveTo(x, y + h, x, y + h - r);
    ctx.lineTo(x, y + r);
    ctx.quadraticCurveTo(x, y, x + r, y);
    ctx.closePath();
  }

  function shapePaint(ctx, layer, w, h) {
    if (Array.isArray(layer.gradient) && layer.gradient.length >= 2) {
      var ang = deg(num(layer.gradientAngle, 180));
      var dx = Math.cos(ang) * w / 2;
      var dy = Math.sin(ang) * h / 2;
      var g = ctx.createLinearGradient(-dx, -dy, dx, dy);
      g.addColorStop(0, col(layer.gradient[0], '#7c5cff'));
      g.addColorStop(1, col(layer.gradient[1], '#22d3ee'));
      return g;
    }
    return col(layer.color, '#7c5cff');
  }

  function drawShape(ctx, layer, opacity) {
    var w = Math.max(1, num(layer.width, 300));
    var h = Math.max(1, num(layer.height, 160));
    var shape = layer.shape || 'rect';
    var paint = shapePaint(ctx, layer, w, h);
    ctx.fillStyle = paint;
    ctx.strokeStyle = paint;
    if (shape === 'rect') {
      roundedRectPath(ctx, -w / 2, -h / 2, w, h, num(layer.radius, 0));
      ctx.fill();
    } else if (shape === 'circle') {
      ctx.beginPath();
      ctx.ellipse(0, 0, w / 2, h / 2, 0, 0, TAU);
      ctx.fill();
    } else if (shape === 'ring') {
      ctx.beginPath();
      ctx.ellipse(0, 0, w / 2, h / 2, 0, 0, TAU);
      ctx.lineWidth = Math.max(1, num(layer.strokeWidth, 12));
      ctx.stroke();
    } else if (shape === 'triangle') {
      ctx.beginPath();
      ctx.moveTo(0, -h / 2);
      ctx.lineTo(w / 2, h / 2);
      ctx.lineTo(-w / 2, h / 2);
      ctx.closePath();
      ctx.fill();
    } else if (shape === 'line') {
      ctx.beginPath();
      ctx.moveTo(-w / 2, 0);
      ctx.lineTo(w / 2, 0);
      ctx.lineWidth = Math.max(1, num(layer.strokeWidth, 6));
      ctx.lineCap = 'round';
      ctx.stroke();
    }
    ctx.globalAlpha = opacity;
  }

  /* ------------------------------------------------------------ clock */
  function drawClock(ctx, layer, opacity, accent) {
    var w = Math.max(20, num(layer.width, 360));
    var h = Math.max(20, num(layer.height, 360));
    var rx = w / 2, ry = h / 2;
    var s = Math.min(rx, ry);
    var fg = col(layer.color, '#ffffff');
    ctx.beginPath();
    ctx.ellipse(0, 0, rx, ry, 0, 0, TAU);
    ctx.fillStyle = col(layer.faceColor, '#0b1026cc');
    ctx.fill();
    ctx.lineWidth = Math.max(2, s * 0.018);
    ctx.strokeStyle = fg;
    ctx.globalAlpha = opacity * 0.35;
    ctx.stroke();
    for (var i = 0; i < 60; i++) {
      var major = i % 5 === 0;
      var a = i / 60 * TAU - Math.PI / 2;
      var r1 = s * (major ? 0.80 : 0.88);
      var r2 = s * 0.93;
      ctx.beginPath();
      ctx.moveTo(Math.cos(a) * r1 * rx / s, Math.sin(a) * r1 * ry / s);
      ctx.lineTo(Math.cos(a) * r2 * rx / s, Math.sin(a) * r2 * ry / s);
      ctx.lineWidth = major ? Math.max(2, s * 0.022) : Math.max(1, s * 0.008);
      ctx.strokeStyle = fg;
      ctx.lineCap = 'round';
      ctx.globalAlpha = opacity * (major ? 0.9 : 0.42);
      ctx.stroke();
    }
    var now = new Date();
    var sec = now.getSeconds() + now.getMilliseconds() / 1000;
    var min = now.getMinutes() + sec / 60;
    var hr = (now.getHours() % 12) + min / 60;
    function hand(frac, lenFrac, width, colr, alpha, tail) {
      ctx.save();
      ctx.rotate(frac * TAU - Math.PI / 2);
      ctx.beginPath();
      ctx.moveTo(-(tail || 0) * s, 0);
      ctx.lineTo(s * lenFrac, 0);
      ctx.lineWidth = Math.max(2, s * width);
      ctx.strokeStyle = colr;
      ctx.lineCap = 'round';
      ctx.globalAlpha = clamp(opacity * alpha, 0, 1);
      ctx.stroke();
      ctx.restore();
    }
    hand(hr / 12, 0.48, 0.05, fg, 1, 0.04);
    hand(min / 60, 0.70, 0.032, fg, 1, 0.05);
    if (layer.showSeconds !== false) hand(sec / 60, 0.80, 0.014, accent, 1, 0.12);
    ctx.beginPath();
    ctx.arc(0, 0, Math.max(3, s * 0.035), 0, TAU);
    ctx.fillStyle = fg;
    ctx.globalAlpha = opacity;
    ctx.fill();
    ctx.beginPath();
    ctx.arc(0, 0, Math.max(1.5, s * 0.015), 0, TAU);
    ctx.fillStyle = accent;
    ctx.fill();
  }

  /* ------------------------------------------------------------ transform / draw */
  function layerTransform(layer, t) {
    var x = num(layer.x, BASE_W / 2);
    var y = num(layer.y, BASE_H / 2);
    var rot = num(layer.rotation, 0);
    var scale = 1;
    var anim = layer.animation || {};
    var type = anim.type || 'none';
    var speed = num(anim.speed, 1) * state.globalSpeed;
    var amount = num(anim.amount, 0);
    var phase = num(anim.phase, 0) * TAU;
    var angle = t * speed * TAU + phase;
    switch (type) {
      case 'float': y += Math.sin(angle) * amount; break;
      case 'sway': x += Math.sin(angle) * amount; break;
      case 'pulse': scale *= 1 + Math.sin(angle) * amount; break;
      case 'spin': rot += t * speed * amount; break;
      case 'orbit':
        x += Math.cos(angle) * amount;
        y += Math.sin(angle) * amount;
        break;
    }
    var par = num(layer.parallax, 0);
    if (par) {
      x += state.mouse.x * 46 * par;
      y += state.mouse.y * 46 * par;
    }
    return { x: x, y: y, rot: rot, scale: scale };
  }

  function drawLayer(ctx, layer, t, opacity, accent) {
    var tr = layerTransform(layer, t);
    ctx.save();
    ctx.globalAlpha = opacity;
    ctx.translate(tr.x, tr.y);
    if (tr.rot) ctx.rotate(deg(tr.rot));
    if (tr.scale !== 1) ctx.scale(tr.scale, tr.scale);
    if (layer.type === 'particles') {
      drawParticles(ctx, layer, t, opacity, state.mouse);
    } else if (layer.type === 'image') {
      var img = state.images[layer.src];
      if (img) {
        var w = Math.max(1, num(layer.width, 800));
        var h = Math.max(1, num(layer.height, 450));
        drawImageFit(ctx, img, -w / 2, -h / 2, w, h, layer.fit || 'stretch');
      }
    } else if (layer.type === 'text') {
      var raw = resolveValue(layer.text);
      if (typeof raw !== 'string') raw = String(raw === undefined ? '' : raw);
      var lines = formatTokens(raw).split('\n');
      var size = Math.max(4, num(layer.size, 64));
      var weight = layer.weight === undefined ? 600 : resolveValue(layer.weight);
      var font = layer.font || 'sans-serif';
      ctx.font = weight + ' ' + size + 'px ' + font;
      ctx.textBaseline = 'middle';
      var align = layer.align || 'center';
      ctx.textAlign = align;
      if (layer.shadow) {
        ctx.shadowColor = 'rgba(0,0,0,0.55)';
        ctx.shadowBlur = size * 0.22;
        ctx.shadowOffsetY = size * 0.06;
      }
      ctx.fillStyle = col(layer.color, '#ffffff');
      var lh = size * 1.2;
      var y0 = -(lines.length - 1) * lh / 2;
      for (var i = 0; i < lines.length; i++) ctx.fillText(lines[i], 0, y0 + i * lh);
    } else if (layer.type === 'shape') {
      drawShape(ctx, layer, opacity);
    } else if (layer.type === 'clock') {
      drawClock(ctx, layer, opacity, accent);
    }
    ctx.restore();
  }

  function drawRipples(ctx, accent) {
    for (var i = state.ripples.length - 1; i >= 0; i--) {
      var r = state.ripples[i];
      var p = clamp(r.age / r.life, 0, 1);
      if (p >= 1) { state.ripples.splice(i, 1); continue; }
      var ease = 1 - Math.pow(1 - p, 3);
      var radius = r.max * ease;
      ctx.save();
      ctx.globalAlpha = Math.pow(1 - p, 1.6) * 0.85;
      ctx.strokeStyle = accent;
      ctx.lineWidth = Math.max(1, 8 * (1 - p));
      ctx.beginPath();
      ctx.arc(r.x, r.y, Math.max(0.1, radius), 0, TAU);
      ctx.stroke();
      ctx.globalAlpha = Math.pow(1 - p, 2) * 0.10;
      ctx.fillStyle = accent;
      ctx.beginPath();
      ctx.arc(r.x, r.y, Math.max(0.1, radius), 0, TAU);
      ctx.fill();
      ctx.restore();
    }
  }

  function drawScene(dt) {
    var ctx = state.ctx, vw = state.vw, vh = state.vh;
    if (!ctx) return;
    var scene = state.scene || {};
    var accent = col(state.settings.accent, typeof scene.rippleColor === 'string' ? scene.rippleColor : '#ffffff');
    ctx.setTransform(state.dpr, 0, 0, state.dpr, 0, 0);
    ctx.globalAlpha = 1;
    ctx.fillStyle = col(scene.background, '#0b1026');
    ctx.fillRect(0, 0, vw, vh);
    var scale = Math.max(vw / BASE_W, vh / BASE_H);
    var offX = (vw - BASE_W * scale) / 2;
    var offY = (vh - BASE_H * scale) / 2;
    state.view = { scale: scale, offX: offX, offY: offY };
    ctx.setTransform(state.dpr * scale, 0, 0, state.dpr * scale, state.dpr * offX, state.dpr * offY);
    var layers = scene.layers || [];
    var t = state.time * state.globalSpeed;
    for (var i = 0; i < layers.length; i++) {
      var layer = layers[i];
      if (!layer || layer.visible === false) continue;
      var op = clamp(num(layer.opacity, 1), 0, 1);
      if (op <= 0) continue;
      drawLayer(ctx, layer, t, op, accent);
    }
    for (var j = 0; j < state.ripples.length; j++) state.ripples[j].age += dt;
    drawRipples(ctx, accent);
    ctx.setTransform(state.dpr, 0, 0, state.dpr, 0, 0);
  }

  /* ------------------------------------------------------------ loop / events */
  function frame(now) {
    window.requestAnimationFrame(frame);
    if (!state.ready) return;
    if (state.paused) { state.last = now; return; }
    var minDelta = 1000 / Math.max(1, state.fps);
    if (state.last && (now - state.last) < minDelta * 0.9) return;
    var dt = state.last ? (now - state.last) / 1000 : 0;
    state.last = now;
    if (dt > 0.25) dt = 0.25;
    if (dt < 0) dt = 0;
    state.time += dt;
    var f = 1 - Math.exp(-dt * 6);
    state.mouse.x += (state.mouse.tx - state.mouse.x) * f;
    state.mouse.y += (state.mouse.ty - state.mouse.y) * f;
    drawScene(dt);
    state.frames++;
  }

  function resize() {
    state.vw = Math.max(1, window.innerWidth || 1);
    state.vh = Math.max(1, window.innerHeight || 1);
    state.dpr = Math.max(1, Math.min(2.5, window.devicePixelRatio || 1));
    if (!state.canvas) return;
    state.canvas.width = Math.max(1, Math.round(state.vw * state.dpr));
    state.canvas.height = Math.max(1, Math.round(state.vh * state.dpr));
    state.canvas.style.width = state.vw + 'px';
    state.canvas.style.height = state.vh + 'px';
    if (state.ctx) {
      state.ctx.imageSmoothingEnabled = true;
      state.ctx.imageSmoothingQuality = 'high';
    }
  }

  function logicalFromClient(cx, cy) {
    var view = state.view || { scale: 1, offX: 0, offY: 0 };
    return {
      lx: (cx - view.offX) / view.scale,
      ly: (cy - view.offY) / view.scale
    };
  }

  function setMouseLogical(lx, ly, active) {
    state.mouse.lx = lx;
    state.mouse.ly = ly;
    state.mouse.tx = clamp(lx / BASE_W * 2 - 1, -1, 1);
    state.mouse.ty = clamp(ly / BASE_H * 2 - 1, -1, 1);
    state.mouse.active = !!active;
  }

  function addRipple(lx, ly) {
    state.ripples.push({ x: lx, y: ly, age: 0, life: 1.35, max: 470 });
    if (state.ripples.length > 12) state.ripples.shift();
  }

  function init() {
    if (state.ready) return;
    state.canvas = document.getElementById('livewall-canvas');
    if (!state.canvas) {
      state.canvas = document.createElement('canvas');
      state.canvas.id = 'livewall-canvas';
      document.body.appendChild(state.canvas);
    }
    state.ctx = state.canvas.getContext('2d', { alpha: false });
    resize();
    window.addEventListener('resize', function () { resize(); });
    window.addEventListener('mousemove', function (e) {
      var p = logicalFromClient(e.clientX, e.clientY);
      setMouseLogical(p.lx, p.ly, true);
    });
    window.addEventListener('mouseleave', function () {
      state.mouse.tx = 0; state.mouse.ty = 0; state.mouse.active = false;
    });
    window.addEventListener('pointerdown', function (e) {
      var p = logicalFromClient(e.clientX, e.clientY);
      setMouseLogical(p.lx, p.ly, true);
      addRipple(p.lx, p.ly);
    });
    state.ready = true;
    drawScene(0);
    window.requestAnimationFrame(frame);
  }

  function load(scene, settings) {
    state.loads++;
    state.scene = (scene && typeof scene === 'object') ? scene : { background: '#0b1026', layers: [] };
    state.settings = (settings && typeof settings === 'object') ? settings : {};
    var fps = Number(state.settings.__fps);
    state.fps = Number.isFinite(fps) && fps > 0 ? clamp(fps, 1, 120) : 60;
    var gs = Number(state.settings.speed);
    state.globalSpeed = Number.isFinite(gs) ? clamp(gs, 0, 20) : 1;
    state.errors = [];
    state.imageErrors = {};
    state.particles = {};
    state.ripples = [];
    state.time = 0;
    state.last = 0;
    ensureImages();
    if (state.ready) drawScene(0);
  }

  /* ------------------------------------------------------------ public API */
  window.__livewallSetPaused = function (p) {
    state.paused = !!p;
    try { document.dispatchEvent(new CustomEvent(p ? 'livewall:pause' : 'livewall:resume')); } catch (e) {}
    return state.paused;
  };
  window.__livewallLoad = function (scene, settings) {
    load(scene, settings);
    return true;
  };
  window.__livewallMouse = function (lx, ly, click) {
    setMouseLogical(Number(lx) || 0, Number(ly) || 0, true);
    if (click) addRipple(Number(lx) || 0, Number(ly) || 0);
    return true;
  };
  window.__livewallDebug = function () {
    var loaded = 0, total = 0;
    var layers = state.scene.layers || [];
    for (var i = 0; i < layers.length; i++) {
      if (layers[i].type === 'image') { total++; if (state.images[layers[i].src]) loaded++; }
    }
    return {
      type: 'scene',
      paused: state.paused,
      frames: state.frames,
      time: Math.round(state.time * 1000) / 1000,
      loads: state.loads,
      ready: state.ready,
      errors: state.errors.concat(window.__livewallErrors || []),
      imagesLoaded: loaded,
      imagesTotal: total,
      ripples: state.ripples.length,
      width: state.vw,
      height: state.vh,
      speed: state.globalSpeed
    };
  };
  window.livewallScene = {
    load: window.__livewallLoad,
    setPaused: window.__livewallSetPaused,
    debug: window.__livewallDebug
  };

  if (typeof window.__LIVEWALL_SCENE__ !== 'undefined') {
    load(window.__LIVEWALL_SCENE__, window.__LIVEWALL_SETTINGS__ || {});
  }
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
