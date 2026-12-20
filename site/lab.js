const LAB_ANCHORS = {
  heavy: { static: 8.88, dynamic: 11.90, guided: 12.06 },
  light: { static: 2.54, dynamic: 2.55, guided: 3.04 },
  reduce: { static: 2.22, dynamic: 2.22, guided: 2.22 }
};

function LabScaleSpeed(anchor, threads) {
  const tval = Math.max(1, Number(threads) || 1);
  if (tval <= 4) return 1 + (anchor - 1) * Math.pow((tval - 1) / 3, 1);
  return 1 + (anchor - 1) * Math.pow(tval / 4, 0.35);
}

(function () {
  const VIZ = { threads: 4, elements: 10000000, workload: "heavy", mode: "static", safety: 0 };
  const cam = { yaw: 0.72, pitch: 0.54, dist: 5.4 };
  const camTarget = { yaw: 0.72, pitch: 0.54, dist: 5.4 };

  const T = (key) => (window.FTL && window.FTL.t ? window.FTL.t(key) : key);
  const P = (en, ru) => ((window.FTL && window.FTL.getLang && window.FTL.getLang() === "ru") ? ru : en);
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

  function scaleSpeed(anchor, threads) {
    const tval = Math.max(1, threads);
    if (tval <= 4) return 1 + (anchor - 1) * Math.pow(tval / 4, 0.8);
    return 1 + (anchor - 1) * Math.pow(tval / 4, 0.35);
  }

  function formatElements(value) {
    if (value >= 1e6) {
      const m = value / 1e6;
      return (m >= 10 ? m.toFixed(0) : m.toFixed(1).replace(/\.0$/, "")) + "M";
    }
    const k = value / 1000;
    return (k >= 10 ? k.toFixed(0) : k.toFixed(1).replace(/\.0$/, "")) + "K";
  }

  function formatBytes(value) {
    if (value >= 1e9) return (value / 1e9).toFixed(2) + " GB";
    if (value >= 1e6) return (value / 1e6).toFixed(1) + " MB";
    if (value >= 1e3) return (value / 1e3).toFixed(1) + " kB";
    return Math.round(value) + " B";
  }

  function elementsFromSlider(value) {
    return Math.round(10000 * Math.pow(10000, value / 1000));
  }

  function currentAnchor() {
    return LAB_ANCHORS[VIZ.workload][VIZ.mode];
  }

  function renderMetrics() {
    const grid = document.getElementById("viz-metrics");
    const note = document.getElementById("viz-safety-note");
    const sat = document.getElementById("viz-saturation-note");
    if (!grid) return;
    const anchor = currentAnchor();
    const speed = LabScaleSpeed(anchor, VIZ.threads);
    const elements = VIZ.elements;
    const buffer = elements * 4;
    const timeIndex = (elements / 1e7) / speed;
    const timeText = timeIndex >= 0.001 ? timeIndex.toFixed(3) : timeIndex.toExponential(2);
    const hard = VIZ.safety === 2;
    const footprint = hard ? (buffer + 96) / buffer : 1;
    const footprintText = "×" + footprint.toFixed(footprint > 1.0005 ? 4 : 3);
    const workLabel = T("lab.work." + VIZ.workload);
    const modeLabel = T("lab.mode." + VIZ.mode);
    const reduceNote = VIZ.workload === "reduce" ? P(" · no per-mode split in current run", " · разбивки по режимам в текущем прогоне нет") : "";
    const speedSub = VIZ.threads + P(" threads · ", " потоков · ") + workLabel + " · " + modeLabel + P(" · anchor 4w @ 10M", " · опора 4 воркера @ 10M") + reduceNote;
    const timeSub = P("single-thread 10M = 1.000 · ", "один поток 10M = 1.000 · ") + formatElements(elements) + P(" elements · ", " элементов · ") + VIZ.threads + P(" threads", " потоков");
    const bufferSub = formatElements(elements) + P(" × 4 B (int array) · payload only", " × 4 Б (массив int) · только payload");
    let metaVal = "0 B";
    let metaSub = P("LIGHT · basic checks · +0 B metadata", "LIGHT · базовые проверки · +0 Б метаданных");
    if (VIZ.safety === 1) metaSub = P("MEDIUM · additional Medium checks · +0 B metadata", "MEDIUM · дополнительные проверки Medium · +0 Б метаданных");
    if (VIZ.safety === 2) {
      metaVal = "+96 B";
      metaSub = P("HARD · +96 B heavy allocator (64 B header + 32 B guard) + live registry · footprint " + footprintText + " (+registry memory)", "HARD · +96 Б тяжёлый аллокатор (64 Б заголовок + 32 Б канарейка) + реестр живых указателей · след памяти " + footprintText + " (+память реестра)");
    }
    const tiles = [
      { label: T("lab.m.speed"), value: "~" + (Math.round(speed * 100) / 100) + "×", sub: speedSub, cls: "accent" },
      { label: T("lab.m.time"), value: timeText, sub: timeSub, cls: "" },
      { label: T("lab.m.buffer"), value: formatBytes(buffer), sub: bufferSub, cls: "" },
      { label: T("lab.m.meta"), value: metaVal, sub: metaSub, cls: hard ? "accent" : "" },
      { label: T("lab.m.string"), value: "16 B", sub: P("ftl::string / ftl::sf::String vs 32 B std::string · SSO 0.72× current / 0.17× 255 B (earlier 0.67–0.88× / 0.49–0.96×)", "ftl::string / ftl::sf::String против 32 Б std::string · SSO 0.72× текущий / 0.17× 255 Б (ранее 0.67–0.88× / 0.49–0.96×)"), cls: "" },
      { label: T("lab.m.startup"), value: "0.079 ms", sub: P("p50 0.079 ms · p99 0.099 ms · current run (earlier ~80/95 µs, prior 0.202/0.449 ms)", "p50 0.079 мс · p99 0.099 мс · текущий прогон (ранее ~80/95 µs, прошлый 0.202/0.449 мс)"), cls: "" }
    ];
    grid.innerHTML = tiles.map((tile) =>
      '<div class="metric"><span class="metric-label">' + tile.label + '</span><span class="metric-val ' + tile.cls + '">' + tile.value + '</span><span class="metric-sub">' + tile.sub + "</span></div>"
    ).join("");
    if (note) note.textContent = T(VIZ.safety === 0 ? "lab.note.light" : (VIZ.safety === 1 ? "lab.note.medium" : "lab.note.hard"));
    if (sat) {
      const saturated = elements > 20000000;
      sat.textContent = T(saturated ? "lab.note.saturation" : "lab.note.saturationOff");
      sat.classList.toggle("is-warn", saturated);
    }
  }

  function buildGeometry() {
    const GRID = 30, HALF = 1.45, G = 0.032;
    const out = [];
    const quad = (points, nx, ny, nz, cx, cz) => {
      const order = [0, 1, 2, 0, 2, 3];
      for (let i = 0; i < order.length; ++i) {
        const p = points[order[i]];
        out.push(p[0], p[1], p[2], nx, ny, nz, cx, cz);
      }
    };
    for (let iz = 0; iz < GRID; ++iz) {
      for (let ix = 0; ix < GRID; ++ix) {
        const cx = (ix / (GRID - 1)) * 2 - 1;
        const cz = (iz / (GRID - 1)) * 2 - 1;
        const x = cx * HALF, z = cz * HALF;
        const x0 = x - G, x1 = x + G, z0 = z - G, z1 = z + G;
        quad([[x0, 1, z0], [x1, 1, z0], [x1, 1, z1], [x0, 1, z1]], 0, 1, 0, cx, cz);
        quad([[x1, 0, z0], [x1, 1, z0], [x1, 1, z1], [x1, 0, z1]], 1, 0, 0, cx, cz);
        quad([[x0, 0, z0], [x0, 1, z0], [x0, 1, z1], [x0, 0, z1]], -1, 0, 0, cx, cz);
        quad([[x0, 0, z1], [x1, 0, z1], [x1, 1, z1], [x0, 1, z1]], 0, 0, 1, cx, cz);
        quad([[x0, 0, z0], [x1, 0, z0], [x1, 1, z0], [x0, 1, z0]], 0, 0, -1, cx, cz);
      }
    }
    return new Float32Array(out);
  }

  const VERT_SRC = `
precision highp float;
attribute vec3 aPos;
attribute vec3 aNormal;
attribute vec2 aCell;
uniform mat4 uMVP;
uniform float uTime;
uniform float uThreads;
uniform float uWorkload;
uniform float uSafety;
uniform float uElem;
varying vec3 vColor;
varying float vShade;

float hash21(vec2 p) {
  p = fract(p * vec2(127.1, 311.7));
  p += dot(p, p + 34.23);
  return fract(p.x * p.y);
}

void main() {
  float edge = step(0.9, max(abs(aCell.x), abs(aCell.y)));
  float phase = aCell.x * 1.8 + aCell.y * 1.4;
  float speed = 0.35 + uWorkload * 0.55 + uThreads * 0.03;
  float wave = 0.5 + 0.5 * sin(phase * (2.0 + uWorkload * 1.6) - uTime * speed + hash21(floor(aCell * 6.0) + 2.0) * 1.2);
  float stripe = 0.5 + 0.5 * sin((aCell.y * 3.0 + aCell.x * 0.35) * max(uThreads, 1.0) * 0.5 - uTime * (0.8 + uWorkload));
  float band = smoothstep(0.68, 0.96, stripe) * clamp(uThreads / 10.0, 0.2, 1.0);
  float radial = 0.92 - 0.5 * length(aCell) * (0.5 + uWorkload * 0.22);
  float baseAmp = 0.28 + 0.5 * uElem;
  float h;
  if (uWorkload > 1.5) {
    h = (0.12 + 0.58 * baseAmp * (0.62 + 0.18 * sin(length(aCell) * 7.0 - uTime * 1.2 + hash21(floor(aCell * 8.0)) * 1.6)) + band * 0.16) * radial;
  } else {
    h = (0.1 + wave * wave * baseAmp * (0.62 + 0.55 * uWorkload) + band * 0.36 * clamp(uThreads / 14.0, 0.1, 1.0)) * radial;
  }
  float edgeLift = edge * (uSafety > 1.5 ? 0.28 : (uSafety > 0.5 ? 0.06 : 0.0));
  float height = max(0.03, h + edgeLift);
  vec3 world = vec3(aCell.x * 1.45, 0.0, aCell.y * 1.45) + vec3(aPos.x, aPos.y * height, aPos.z);
  vec3 stone = mix(vec3(0.42, 0.45, 0.48), vec3(0.62, 0.6, 0.55), clamp(aCell.x * 0.5 + 0.5, 0.0, 1.0));
  vec3 lime = vec3(0.612, 0.8, 0.396);
  float mixv = clamp(band * 0.95 + wave * 0.2 + (aCell.y + 1.0) * 0.1, 0.0, 1.0);
  vec3 color = mix(stone, lime, mixv * 0.82);
  if (uSafety > 1.5 && edge > 0.5) color = vec3(0.81, 0.52, 0.41);
  else if (uSafety > 0.5 && edge > 0.5) color = vec3(0.79, 0.63, 0.35);
  float lift = 0.45 + 0.55 * clamp(height / 1.05, 0.0, 1.0);
  float depth = 1.0 - clamp((-world.z + 1.8) / 4.2, 0.0, 1.0);
  float fog = mix(0.68, 1.0, depth);
  vColor = color * lift * fog;
  vec3 lightDir = normalize(vec3(0.4, 0.85, 0.35));
  float diff = max(dot(normalize(aNormal), lightDir), 0.0);
  vShade = 0.42 + 0.42 * diff + 0.16 * step(0.5, aNormal.y);
  gl_Position = uMVP * vec4(world, 1.0);
}
`;

  const FRAG_SRC = `
precision mediump float;
varying vec3 vColor;
varying float vShade;
void main() {
  gl_FragColor = vec4(vColor * vShade, 1.0);
}
`;

  function mat4Perspective(fovy, aspect, near, far) {
    const f = 1 / Math.tan(fovy / 2);
    const nf = 1 / (near - far);
    return new Float32Array([
      f / aspect, 0, 0, 0,
      0, f, 0, 0,
      0, 0, (far + near) * nf, -1,
      0, 0, 2 * far * near * nf, 0
    ]);
  }

  function mat4LookAt(eye, center, up) {
    const zx = eye[0] - center[0], zy = eye[1] - center[1], zz = eye[2] - center[2];
    let len = Math.hypot(zx, zy, zz) || 1;
    const z0 = zx / len, z1 = zy / len, z2 = zz / len;
    let xx = up[1] * z2 - up[2] * z1;
    let xy = up[2] * z0 - up[0] * z2;
    let xz = up[0] * z1 - up[1] * z0;
    len = Math.hypot(xx, xy, xz) || 1;
    xx /= len; xy /= len; xz /= len;
    const y0 = z1 * xz - z2 * xy;
    const y1 = z2 * xx - z0 * xz;
    const y2 = z0 * xy - z1 * xx;
    return new Float32Array([
      xx, y0, z0, 0,
      xy, y1, z1, 0,
      xz, y2, z2, 0,
      -(xx * eye[0] + xy * eye[1] + xz * eye[2]),
      -(y0 * eye[0] + y1 * eye[1] + y2 * eye[2]),
      -(z0 * eye[0] + z1 * eye[1] + z2 * eye[2]),
      1
    ]);
  }

  function mat4Multiply(a, b) {
    const out = new Float32Array(16);
    for (let col = 0; col < 4; ++col) {
      for (let row = 0; row < 4; ++row) {
        out[col * 4 + row] =
          a[row] * b[col * 4] +
          a[4 + row] * b[col * 4 + 1] +
          a[8 + row] * b[col * 4 + 2] +
          a[12 + row] * b[col * 4 + 3];
      }
    }
    return out;
  }

  function compileShader(gl, type, source) {
    const shader = gl.createShader(type);
    if (!shader) return null;
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      gl.deleteShader(shader);
      return null;
    }
    return shader;
  }

  function createGlRenderer(gl) {
    const vs = compileShader(gl, gl.VERTEX_SHADER, VERT_SRC);
    const fs = compileShader(gl, gl.FRAGMENT_SHADER, FRAG_SRC);
    if (!vs || !fs) return null;
    const prog = gl.createProgram();
    if (!prog) return null;
    gl.attachShader(prog, vs);
    gl.attachShader(prog, fs);
    gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
      gl.deleteProgram(prog);
      return null;
    }
    const data = buildGeometry();
    const buf = gl.createBuffer();
    if (!buf) return null;
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW);
    const stride = 8 * 4;
    const locPos = gl.getAttribLocation(prog, "aPos");
    const locNormal = gl.getAttribLocation(prog, "aNormal");
    const locCell = gl.getAttribLocation(prog, "aCell");
    const loc = {
      mvp: gl.getUniformLocation(prog, "uMVP"),
      time: gl.getUniformLocation(prog, "uTime"),
      threads: gl.getUniformLocation(prog, "uThreads"),
      workload: gl.getUniformLocation(prog, "uWorkload"),
      safety: gl.getUniformLocation(prog, "uSafety"),
      elem: gl.getUniformLocation(prog, "uElem")
    };
    const vertexCount = data.length / 8;
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.LEQUAL);
    gl.disable(gl.CULL_FACE);
    gl.clearColor(0.0706, 0.0824, 0.0941, 1.0);
    return {
      draw: function (w, h, simTime) {
        gl.viewport(0, 0, w, h);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.useProgram(prog);
        gl.bindBuffer(gl.ARRAY_BUFFER, buf);
        if (locPos >= 0) {
          gl.enableVertexAttribArray(locPos);
          gl.vertexAttribPointer(locPos, 3, gl.FLOAT, false, stride, 0);
        }
        if (locNormal >= 0) {
          gl.enableVertexAttribArray(locNormal);
          gl.vertexAttribPointer(locNormal, 3, gl.FLOAT, false, stride, 12);
        }
        if (locCell >= 0) {
          gl.enableVertexAttribArray(locCell);
          gl.vertexAttribPointer(locCell, 2, gl.FLOAT, false, stride, 24);
        }
        const center = [0, 0.5, 0];
        const cp = Math.cos(cam.pitch), sp = Math.sin(cam.pitch);
        const eye = [Math.sin(cam.yaw) * cp * cam.dist, center[1] + sp * cam.dist, Math.cos(cam.yaw) * cp * cam.dist];
        const view = mat4LookAt(eye, center, [0, 1, 0]);
        const proj = mat4Perspective(0.78, w / h, 0.1, 40);
        const mvp = mat4Multiply(proj, view);
        const wl = VIZ.workload === "light" ? 0 : (VIZ.workload === "heavy" ? 1 : 2);
        const elem = clamp((Math.log10(VIZ.elements) - 4) / 4, 0, 1);
        gl.uniformMatrix4fv(loc.mvp, false, mvp);
        gl.uniform1f(loc.time, simTime);
        gl.uniform1f(loc.threads, VIZ.threads);
        gl.uniform1f(loc.workload, wl);
        gl.uniform1f(loc.safety, VIZ.safety);
        gl.uniform1f(loc.elem, elem);
        gl.drawArrays(gl.TRIANGLES, 0, vertexCount);
      }
    };
  }

  function create2dRenderer(ctx) {
    const GRID = 20;
    const SPAN = 1.45;
    return {
      draw: function (w, h, time) {
        ctx.fillStyle = "#121518";
        ctx.fillRect(0, 0, w, h);
        const scale = (Math.min(w, h) / 6.8) * (5.4 / Math.max(2.2, cam.dist));
        const cx = w / 2;
        const cy = h * 0.64;
        const cosY = Math.cos(cam.yaw), sinY = Math.sin(cam.yaw);
        const tilt = 0.42 + cam.pitch * 0.34;
        const threads = VIZ.threads;
        const wl = VIZ.workload === "light" ? 0 : (VIZ.workload === "heavy" ? 1 : 2);
        const safety = VIZ.safety;
        const elem = clamp((Math.log10(VIZ.elements) - 4) / 4, 0, 1);
        const cells = [];
        for (let iz = 0; iz < GRID; ++iz) {
          for (let ix = 0; ix < GRID; ++ix) {
            const nx = (ix / (GRID - 1)) * 2 - 1;
            const nz = (iz / (GRID - 1)) * 2 - 1;
            const x = nx * SPAN, z = nz * SPAN;
            const rx = x * cosY - z * sinY;
            const rz = x * sinY + z * cosY;
            const edge = Math.max(Math.abs(nx), Math.abs(nz)) > 0.9 ? 1 : 0;
            const wave = 0.5 + 0.5 * Math.sin((nx * 1.8 + nz * 1.4) * (2.0 + wl * 1.6) - time * (0.35 + wl * 0.55 + threads * 0.03));
            const stripe = 0.5 + 0.5 * Math.sin((nz * 3.0 + nx * 0.35) * threads * 0.5 - time * (0.8 + wl));
            const band = clamp((stripe - 0.68) / 0.28, 0, 1) * clamp(threads / 10, 0.2, 1);
            const radial = 0.92 - 0.5 * Math.hypot(nx, nz) * (0.5 + wl * 0.22);
            const baseAmp = 0.28 + 0.5 * elem;
            let height;
            if (wl === 2) {
              height = (0.12 + 0.58 * baseAmp * (0.62 + 0.18 * Math.sin(Math.hypot(nx, nz) * 7 - time * 1.2))) * radial;
            } else {
              height = (0.1 + wave * wave * baseAmp * (0.62 + 0.55 * wl) + band * 0.36 * clamp(threads / 14, 0.1, 1)) * radial;
            }
            height = Math.max(0.03, height + edge * (safety === 2 ? 0.28 : (safety === 1 ? 0.06 : 0)));
            cells.push({
              sx: cx + rx * scale, baseY: cy + rz * scale * tilt, rz: rz, h: height,
              nx: nx, edge: edge, wave: wave, band: band
            });
          }
        }
        cells.sort((a, b) => a.rz - b.rz);
        const colW = Math.max(1.5, (2.9 / GRID) * scale * 0.44);
        for (let i = 0; i < cells.length; ++i) {
          const c = cells[i];
          const hpx = c.h * scale * 1.15;
          const leftX = c.sx - colW, rightX = c.sx + colW;
          const ty = c.baseY - hpx, by = c.baseY;
          const stoneA = [107, 115, 122], stoneB = [158, 153, 140], lime = [156, 204, 101];
          const stoneMix = clamp(c.nx * 0.5 + 0.5, 0, 1);
          let col = stoneA.map((v, idx) => v + (stoneB[idx] - v) * stoneMix);
          const mixv = clamp(c.band * 0.95 + c.wave * 0.2 + (c.nx + 1) * 0.05, 0, 1) * 0.82;
          col = col.map((v, idx) => v + (lime[idx] - v) * mixv);
          if (safety === 2 && c.edge) col = [207, 133, 105];
          else if (safety === 1 && c.edge) col = [201, 160, 89];
          const lift = 0.45 + 0.55 * Math.min(1, c.h / 1.05);
          const depth = 1 - clamp((-c.rz + 1.8) / 4.2, 0, 1);
          const fog = 0.68 + 0.32 * depth;
          col = col.map((v) => v * lift * fog);
          const rgb = (f) => "rgb(" + Math.round(col[0] * f) + "," + Math.round(col[1] * f) + "," + Math.round(col[2] * f) + ")";
          ctx.fillStyle = rgb(0.74);
          ctx.beginPath();
          ctx.moveTo(leftX, ty);
          ctx.lineTo(c.sx, ty + colW * 0.5);
          ctx.lineTo(c.sx, by + colW * 0.5);
          ctx.lineTo(leftX, by);
          ctx.closePath();
          ctx.fill();
          ctx.fillStyle = rgb(0.9);
          ctx.beginPath();
          ctx.moveTo(c.sx, ty + colW * 0.5);
          ctx.lineTo(rightX, ty);
          ctx.lineTo(rightX, by);
          ctx.lineTo(c.sx, by + colW * 0.5);
          ctx.closePath();
          ctx.fill();
          ctx.fillStyle = rgb(1);
          ctx.beginPath();
          ctx.moveTo(leftX, ty);
          ctx.lineTo(c.sx, ty - colW * 0.5);
          ctx.lineTo(rightX, ty);
          ctx.lineTo(c.sx, ty + colW * 0.5);
          ctx.closePath();
          ctx.fill();
        }
      }
    };
  }

  function initLab() {
    const wrap = document.getElementById("viz-wrap");
    let canvas = document.getElementById("viz-canvas");
    const backendEl = document.getElementById("viz-backend");
    const fpsEl = document.getElementById("viz-fps");
    if (!wrap || !canvas) return;
    const opts = { antialias: true, alpha: false, powerPreference: "high-performance" };
    let gl = null;
    try {
      gl = canvas.getContext("webgl2", opts) || canvas.getContext("webgl", opts) || canvas.getContext("experimental-webgl", opts);
    } catch (error) {
      gl = null;
    }
    let renderer = null;
    if (gl) {
      renderer = createGlRenderer(gl);
      if (renderer && backendEl) {
        const isGl2 = typeof WebGL2RenderingContext !== "undefined" && gl instanceof WebGL2RenderingContext;
        backendEl.textContent = isGl2 ? "WEBGL2" : "WEBGL";
      }
    }
    if (!renderer) {
      const fresh = canvas.cloneNode(false);
      fresh.id = "viz-canvas";
      canvas.replaceWith(fresh);
      canvas = fresh;
      let ctx = null;
      try {
        ctx = canvas.getContext("2d");
      } catch (error) {
        ctx = null;
      }
      if (!ctx) {
        if (backendEl) backendEl.textContent = "NO RENDERER";
        return;
      }
      renderer = create2dRenderer(ctx);
      if (backendEl) backendEl.textContent = "CANVAS 2D";
    }

    const threadsInput = document.getElementById("viz-threads");
    const threadsOut = document.getElementById("viz-threads-out");
    const elementsInput = document.getElementById("viz-elements");
    const elementsOut = document.getElementById("viz-elements-out");
    const workloadBox = document.getElementById("viz-workload");
    const modeBox = document.getElementById("viz-mode");
    const safetyBox = document.getElementById("viz-safety");
    const resetBtn = document.getElementById("viz-reset");

    function syncControls() {
      if (threadsInput) threadsInput.value = String(VIZ.threads);
      if (threadsOut) threadsOut.textContent = String(VIZ.threads);
      if (elementsInput) elementsInput.value = String(Math.round(Math.log(VIZ.elements / 10000) / Math.log(10000) * 1000));
      if (elementsOut) elementsOut.textContent = formatElements(VIZ.elements);
      if (workloadBox) workloadBox.querySelectorAll("[data-workload]").forEach((btn) => btn.classList.toggle("active", btn.getAttribute("data-workload") === VIZ.workload));
      if (modeBox) modeBox.querySelectorAll("[data-mode]").forEach((btn) => btn.classList.toggle("active", btn.getAttribute("data-mode") === VIZ.mode));
      if (safetyBox) safetyBox.querySelectorAll("[data-safety]").forEach((btn) => btn.classList.toggle("active", Number(btn.getAttribute("data-safety")) === VIZ.safety));
      renderMetrics();
    }

    if (threadsInput) {
      threadsInput.addEventListener("input", () => {
        VIZ.threads = clamp(Number(threadsInput.value) || 1, 1, 24);
        syncControls();
      });
    }
    if (elementsInput) {
      elementsInput.addEventListener("input", () => {
        VIZ.elements = elementsFromSlider(Number(elementsInput.value) || 0);
        syncControls();
      });
    }
    if (workloadBox) {
      workloadBox.addEventListener("click", (event) => {
        const btn = event.target.closest("[data-workload]");
        if (!btn) return;
        VIZ.workload = btn.getAttribute("data-workload");
        syncControls();
      });
    }
    if (modeBox) {
      modeBox.addEventListener("click", (event) => {
        const btn = event.target.closest("[data-mode]");
        if (!btn) return;
        VIZ.mode = btn.getAttribute("data-mode");
        syncControls();
      });
    }
    if (safetyBox) {
      safetyBox.addEventListener("click", (event) => {
        const btn = event.target.closest("[data-safety]");
        if (!btn) return;
        VIZ.safety = Number(btn.getAttribute("data-safety")) || 0;
        syncControls();
      });
    }
    if (resetBtn) {
      resetBtn.addEventListener("click", () => {
        camTarget.yaw = 0.72;
        camTarget.pitch = 0.54;
        camTarget.dist = 5.4;
      });
    }

    let dragging = false;
    let lastX = 0, lastY = 0;
    let pointerId = null;
    wrap.addEventListener("pointerdown", (event) => {
      if (event.button !== undefined && event.button !== 0) return;
      dragging = true;
      pointerId = event.pointerId;
      lastX = event.clientX;
      lastY = event.clientY;
      try {
        wrap.setPointerCapture(event.pointerId);
      } catch (error) {
        pointerId = null;
      }
    });
    wrap.addEventListener("pointermove", (event) => {
      if (!dragging || (pointerId !== null && event.pointerId !== pointerId)) return;
      const dx = event.clientX - lastX;
      const dy = event.clientY - lastY;
      lastX = event.clientX;
      lastY = event.clientY;
      camTarget.yaw -= dx * 0.008;
      camTarget.pitch = clamp(camTarget.pitch + dy * 0.006, 0.14, 1.22);
    });
    function endDrag(event) {
      if (!dragging) return;
      if (pointerId !== null && event && event.pointerId !== pointerId) return;
      dragging = false;
      pointerId = null;
    }
    wrap.addEventListener("pointerup", endDrag);
    wrap.addEventListener("pointercancel", endDrag);
    wrap.addEventListener("lostpointercapture", () => {
      dragging = false;
      pointerId = null;
    });
    wrap.addEventListener("wheel", (event) => {
      event.preventDefault();
      camTarget.dist = clamp(camTarget.dist * Math.exp(event.deltaY * 0.0012), 2.6, 9.0);
    }, { passive: false });

    const reduceMotion = !!(window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches);
    let visible = true;
    if ("IntersectionObserver" in window) {
      const observer = new IntersectionObserver((entries) => {
        entries.forEach((entry) => { visible = entry.isIntersecting; });
      }, { threshold: 0.02 });
      observer.observe(wrap);
    }

    let lastTime = performance.now();
    let simTime = 0;
    let fpsFrames = 0;
    let fpsAccum = 0;

    function resizeCanvas() {
      const rect = wrap.getBoundingClientRect();
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const width = Math.max(1, Math.round(rect.width * dpr));
      const height = Math.max(1, Math.round(rect.height * dpr));
      if (canvas.width !== width || canvas.height !== height) {
        canvas.width = width;
        canvas.height = height;
      }
      return { width: width, height: height };
    }

    function frame(now) {
      const rawDt = Math.max(0.0001, (now - lastTime) / 1000);
      lastTime = now;
      if (visible && !document.hidden) {
        const dt = Math.min(0.05, rawDt);
        simTime += dt;
        const ease = 1 - Math.exp(-dt * 10);
        cam.yaw += (camTarget.yaw - cam.yaw) * ease;
        cam.pitch += (camTarget.pitch - cam.pitch) * ease;
        cam.dist += (camTarget.dist - cam.dist) * ease;
        if (!dragging && !reduceMotion) camTarget.yaw += dt * 0.07;
        const size = resizeCanvas();
        renderer.draw(size.width, size.height, simTime);
        fpsFrames += 1;
        fpsAccum += rawDt;
        if (fpsAccum >= 0.5) {
          if (fpsEl) fpsEl.textContent = Math.round(fpsFrames / fpsAccum) + " FPS";
          fpsFrames = 0;
          fpsAccum = 0;
        }
      }
      window.requestAnimationFrame(frame);
    }

    document.addEventListener("ftl:lang", () => {
      renderMetrics();
    });

    syncControls();
    window.requestAnimationFrame(frame);
  }

  if (typeof document === "undefined") return;
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", initLab);
  } else {
    initLab();
  }
})();

if (typeof module !== "undefined" && module.exports) {
  module.exports = { scaleSpeed: LabScaleSpeed, anchors: LAB_ANCHORS };
}
