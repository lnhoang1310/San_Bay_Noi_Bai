/* ===== Trang nap firmware / trang thai mach do Outer Marker =====
 * API (net_update_fw.c):
 *   GET  /api/status                 trang thai (khong can dang nhap)
 *   POST /api/login  {"password"}    -> {"ok","token"}
 *   POST /api/ota    (X-Token, body = file .bin)
 *   POST /api/reboot (X-Token)
 * Viet kieu ES5 de chay ca tren trinh duyet captive portal doi cu. */
(function () {
  "use strict";

  var $ = function (id) { return document.getElementById(id); };
  var token = "";
  var otaBusy = false;

  /* ================= GOI API ================= */

  function api(path, body, timeoutMs) {
    return new Promise(function (resolve, reject) {
      var x = new XMLHttpRequest();
      x.open(body ? "POST" : "GET", path);
      x.timeout = timeoutMs || 6000;
      if (body) x.setRequestHeader("Content-Type", "application/json");
      if (token) x.setRequestHeader("X-Token", token);
      x.onload = function () {
        if (x.status === 401) { logout(true); reject(401); return; }
        if (x.status !== 200) { reject(x.status); return; }
        try { resolve(JSON.parse(x.responseText)); } catch (e) { reject(e); }
      };
      x.onerror = x.ontimeout = function () { reject(0); };
      x.send(body ? JSON.stringify(body) : null);
    });
  }

  /* ================= HIEN THI ================= */

  function esc(s) {
    return String(s).replace(/[&<>"']/g, function (c) { return "&#" + c.charCodeAt(0) + ";"; });
  }

  var msgTimer = null;
  function showMsg(cls, title, text, hideMs) {
    var m = $("msg");
    clearTimeout(msgTimer);
    m.className = "msg " + cls;
    m.innerHTML = (title ? "<b>" + esc(title) + "</b>" : "") + esc(text || "");
    m.scrollIntoView({ block: "nearest" });
    if (hideMs) msgTimer = setTimeout(function () { m.className = "msg"; }, hideMs);
  }

  function dur(s) {
    s = Math.floor(s);
    var d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
    if (d) return d + " ngày " + h + " giờ";
    if (h) return h + " giờ " + m + " phút";
    return m + " phút " + (s % 60) + " giây";
  }

  function size(b) {
    if (b >= 1048576) return (b / 1048576).toFixed(1) + " MB";
    if (b >= 1024) return (b / 1024).toFixed(1) + " KB";
    return b + " B";
  }

  function dot(on, text) {
    return '<span class="dot ' + (on ? "on" : "off") + '"></span>' + esc(text);
  }

  function showStatus(s) {
    $("id").textContent = s.id || "—";
    $("hw").textContent = s.hw || "—";
    $("fw").textContent = s.fw || "—";
    var o = s.om || {};
    function tx(t) {
      if (!t) return "—";
      if (!t.ok) return dot(false, "Lỗi kênh đo");
      return dot(t.on, (t.on ? "LED sáng" : "LED tắt") + " · " + t.mv + " mV");
    }
    $("s-tx1").innerHTML = tx(o.tx1);
    $("s-tx2").innerHTML = tx(o.tx2);
  function sw(t) {
    if (!t) return "—";
    if (!t.ok) return dot(false, "Lỗi kênh đo");
    return dot(t.on, (t.on ? "ВКЛ." : "ОТКЛ.") + " · " + t.mv + " mV");
  }
  $("s-net1").innerHTML = sw(o.net1);
  $("s-net2").innerHTML = sw(o.net2);
    var g = o.gw || {};
    $("s-gw").innerHTML = dot(g.online, g.online ? "Đang kết nối (RS485)"
                              : (g.requests ? "Mất kết nối (" + dur(g.ago) + " trước)" : "Chưa có lệnh hỏi"));
    $("s-req").textContent = (g.requests || 0) + " lệnh" + (g.nacks ? " · " + g.nacks + " lệnh lạ" : "");

    $("s-heap").textContent = "RAM " + size(s.heap || 0) + " · PSRAM " + size(s.psram || 0);
    $("s-up").textContent = dur(s.uptime || 0);
    $("s-part").textContent = s.part || "—";
    $("s-build").textContent = (s.build || "") + " · IDF " + (s.idf || "");
    showAdc(s.adc || []);
    if (token) fillThr(s.adc || []);
  }

  /* ================= CAU HINH NGUONG (can dang nhap) ================= */
  var thrBuilt = false;
  var thrDirty = [false, false, false, false]; /* dang sua tay -> khong ghi de tu /api/status */

  function buildThr(list) {
    var h = "";
    list.forEach(function (a, i) {
      h += '<div class="tr" data-ch="' + i + '">' +
        '<div class="tt"><span><b>' + esc(a.port) + "</b> · " + esc(a.name) + '</span><span class="tag" id="t-tag' + i + '"></span></div>' +
        '<div class="g">' +
          '<div><label for="t-on' + i + '">Ngưỡng ON (mV)</label><input id="t-on' + i + '" type="number" min="0" max="3300" step="10" inputmode="numeric"></div>' +
          '<div><label for="t-off' + i + '">Ngưỡng OFF (mV)</label><input id="t-off' + i + '" type="number" min="0" max="3300" step="10" inputmode="numeric"></div>' +
        "</div>" +
        '<select id="t-hi' + i + '"><option value="0">Cao hơn là OFF (điện áp giảm khi ON)</option>' +
          '<option value="1">Cao hơn là ON (điện áp tăng khi ON)</option></select>' +
        '<div class="bt"><button class="btn" type="button" data-act="save">Lưu</button>' +
          '<button class="btn gh" type="button" data-act="reset">Mặc định</button>' +
          '<button class="btn gh" type="button" data-act="now">Lấy điện áp hiện tại</button></div>' +
        '<div class="rs" id="t-rs' + i + '"></div>' +
        "</div>";
    });
    $("thr").innerHTML = h;
    list.forEach(function (a, i) {
      ["t-on", "t-off", "t-hi"].forEach(function (p) {
        $(p + i).addEventListener("input", function () { thrDirty[i] = true; });
        $(p + i).addEventListener("change", function () { thrDirty[i] = true; });
      });
    });
    thrBuilt = true;
  }

  var lastAdc = [];
  function fillThr(list) {
    if (!list.length) return;
    lastAdc = list;
    if (!thrBuilt) buildThr(list);
    list.forEach(function (a, i) {
      var tag = $("t-tag" + i);
      tag.textContent = a.custom ? "đã sửa trên web" : "mặc định firmware";
      tag.className = "tag" + (a.custom ? " cus" : "");
      if (thrDirty[i]) return;
      $("t-on" + i).value = a.on_mv;
      $("t-off" + i).value = a.off_mv;
      $("t-hi" + i).value = a.on_high ? "1" : "0";
    });
  }

  function thrResult(i, ok, text) {
    var r = $("t-rs" + i);
    r.className = "rs " + (ok ? "ok" : "err");
    r.textContent = text;
  }

  $("thr").addEventListener("click", function (e) {
    var b = e.target.closest("button[data-act]");
    if (!b) return;
    var i = +b.closest(".tr").getAttribute("data-ch");
    var act = b.getAttribute("data-act");
    if (act === "now") {
      /* Goi y: dien ap hien tai -> dien vao o cua trang thai dang co */
      var a = lastAdc[i];
      if (!a) return;
      thrResult(i, true, "Điện áp hiện tại " + a.mv + " mV (đang " + (a.on ? "ON" : "OFF") +
        "). Đặt ngưỡng " + (a.on ? "ON" : "OFF") + " cách mức này một khoảng an toàn.");
      return;
    }
    var body = { ch: i };
    if (act === "reset") body.reset = true;
    else {
      body.on_mv = parseInt($("t-on" + i).value, 10);
      body.off_mv = parseInt($("t-off" + i).value, 10);
      body.on_high = $("t-hi" + i).value === "1";
      if (isNaN(body.on_mv) || isNaN(body.off_mv)) { thrResult(i, false, "Nhập đủ 2 ngưỡng."); return; }
    }
    b.disabled = true;
    api("/api/config", body).then(function (r) {
      b.disabled = false;
      thrResult(i, r.ok, r.msg || (r.ok ? "Đã lưu." : "Lỗi."));
      if (r.ok) { thrDirty[i] = false; refresh(); }
    }).catch(function (e) {
      b.disabled = false;
      if (e !== 401) thrResult(i, false, "Không liên lạc được với mạch.");
    });
  });

  /* ================= DEBUG 4 CONG ANALOG ================= */
  var ADC_MAX = 3100;          /* mV toi da do duoc (suy hao 12 dB) */
  var adcSess = [];            /* min / max tu luc mo trang */

  function pct(mv) { return Math.max(0, Math.min(100, mv * 100 / ADC_MAX)); }

  function showAdc(list) {
    var h = "";
    list.forEach(function (a, i) {
      var ss = adcSess[i];
      if (a.ok) {
        if (!ss) ss = adcSess[i] = { min: a.min, max: a.max };
        ss.min = Math.min(ss.min, a.min);
        ss.max = Math.max(ss.max, a.max);
      }
      var stateTxt = !a.ok ? "LỖI ĐỌC ADC" : (a.on ? "ON" : "OFF") + (a.raw !== a.on ? " (đang giữ)" : "");
      var rule = a.on_high
        ? "ON ≥ " + a.on_mv + " · OFF ≤ " + a.off_mv
        : "ON ≤ " + a.on_mv + " · OFF ≥ " + a.off_mv;
      h += '<div class="ch">' +
        '<div class="top"><span class="nm"><b>' + esc(a.port) + "</b> · IO" + a.gpio + " · " + esc(a.name) + "</span>" +
        '<span class="mv">' + (a.ok ? a.mv : "—") + " <small>mV</small></span></div>" +
        '<div class="bar">' +
          (ss ? '<div class="rng" style="left:' + pct(ss.min) + "%;width:" + Math.max(0.5, pct(ss.max) - pct(ss.min)) + '%"></div>' : "") +
          '<div class="fill' + (a.on ? " on" : "") + '" style="width:' + pct(a.mv) + '%"></div>' +
          '<div class="th on" style="left:' + pct(a.on_mv) + '%"></div>' +
          '<div class="th off" style="left:' + pct(a.off_mv) + '%"></div>' +
        "</div>" +
        '<div class="meta"><span>' + dot(a.on, stateTxt) + "</span>" +
        "<span>1 s: " + a.min + "–" + a.max + "</span>" +
        "<span>Từ lúc mở trang: " + (ss ? ss.min + "–" + ss.max : "—") + "</span>" +
        "<span>" + rule + "</span></div>" +
        "</div>";
    });
    $("adc").innerHTML = h || '<div class="ch">Chưa có dữ liệu</div>';
  }

  function refresh() {
    if (otaBusy) return;
    api("/api/status").then(showStatus).catch(function () {});
  }

  /* ================= DANG NHAP ================= */

  function login() {
    var pw = $("pw").value;
    if (!pw) { showMsg("err", "Nhập mật khẩu quản trị", ""); return; }
    var b = $("b-login");
    b.disabled = true;
    api("/api/login", { password: pw })
      .then(function (r) {
        b.disabled = false;
        if (!r.ok) { showMsg("err", r.msg || "Sai mật khẩu.", ""); $("pw").select(); return; }
        token = r.token;
        $("pw").value = "";
        $("c-login").hidden = true;
        $("c-ota").hidden = false;
        $("c-cfg").hidden = false;
        thrDirty = [false, false, false, false];
        refresh();
        $("msg").className = "msg";
      })
      .catch(function () { b.disabled = false; showMsg("err", "Không liên lạc được với mạch", "Thử lại."); });
  }

  function logout(expired) {
    token = "";
    $("c-login").hidden = false;
    $("c-ota").hidden = true;
    $("c-cfg").hidden = true;
    if (expired) showMsg("err", "Phiên đăng nhập đã hết hạn", "Nhập lại mật khẩu quản trị.");
  }

  /* ================= NAP FIRMWARE ================= */

  $("file").onchange = function () {
    var f = this.files[0];
    $("b-ota").disabled = !f;
    if (f && !/\.bin$/i.test(f.name)) showMsg("err", "File không phải .bin", f.name);
    else $("msg").className = "msg";
  };

  /* Sau khi nap xong: cho gateway khoi dong lai roi bao */
  function waitReboot(oldBuild) {
    var t0 = Date.now();
    function poll() {
      api("/api/status", null, 3000).then(function (s) {
        if (s.uptime < 120 || s.build !== oldBuild) {
          otaBusy = false;
          showStatus(s);
          showMsg("ok", "Mạch đã chạy firmware mới", "FW " + s.fw + " · phân vùng " + s.part);
          logout(false);
          return;
        }
        next();
      }).catch(next);
    }
    function next() {
      if (Date.now() - t0 > 90000) {
        otaBusy = false;
        showMsg("err", "Chưa thấy mạch khởi động lại",
                "Kết nối lại WiFi của mạch rồi tải lại trang để kiểm tra phiên bản.");
        return;
      }
      setTimeout(poll, 3000);
    }
    setTimeout(poll, 6000);
  }

  function ota() {
    var f = $("file").files[0];
    if (!f || otaBusy) return;
    var b = $("b-ota");
    otaBusy = true;
    b.disabled = true;
    b.innerHTML = '<span class="spin"></span>&nbsp; Đang nạp…';
    $("prog").hidden = false;
    setPct(0);
    showMsg("inf", "Đang nạp " + f.name + " (" + size(f.size) + ")", "Giữ điện thoại / máy tính ở gần, không tắt nguồn mạch.");
    var oldBuild = $("s-build").textContent.split(" · ")[0];

    var x = new XMLHttpRequest();
    x.open("POST", "/api/ota");
    x.setRequestHeader("Content-Type", "application/octet-stream");
    x.setRequestHeader("X-Token", token);
    x.timeout = 300000;
    x.upload.onprogress = function (e) {
      if (e.lengthComputable) setPct(Math.floor(100 * e.loaded / e.total));
    };
    function fail(text) {
      otaBusy = false;
      b.disabled = false;
      b.textContent = "Nạp firmware";
      $("prog").hidden = true;
      showMsg("err", "Nạp firmware không thành công", text);
    }
    x.onload = function () {
      if (x.status === 401) { otaBusy = false; b.textContent = "Nạp firmware"; logout(true); return; }
      var r = null;
      try { r = JSON.parse(x.responseText); } catch (e) {}
      if (!r || !r.ok) { fail(r && r.msg ? r.msg : "Lỗi " + x.status); return; }
      setPct(100);
      b.textContent = "Đang khởi động lại…";
      showMsg("inf", "Nạp xong", "Mạch đang khởi động lại, chờ khoảng 30 giây. Nếu điện thoại rớt WiFi của mạch, kết nối lại.");
      waitReboot(oldBuild);
    };
    x.onerror = x.ontimeout = function () { fail("Mất kết nối với mạch trong lúc nạp. Thử lại."); };
    x.send(f);
  }

  function setPct(p) {
    $("bar").style.width = p + "%";
    $("pct").textContent = p + "%";
  }

  var rebootArmed = 0;
  function reboot() {
    var b = $("b-reboot");
    if (Date.now() - rebootArmed > 4000) {
      rebootArmed = Date.now();
      b.textContent = "Bấm lần nữa để khởi động lại";
      setTimeout(function () { b.textContent = "Khởi động lại mạch"; }, 4000);
      return;
    }
    rebootArmed = 0;
    b.textContent = "Khởi động lại mạch";
    api("/api/reboot", {}).then(function () {
      showMsg("inf", "Mạch đang khởi động lại", "Chờ khoảng 30 giây rồi tải lại trang.");
      logout(false);
    }).catch(function () {});
  }

  /* ================= SU KIEN ================= */

  document.addEventListener("click", function (e) {
    var eye = e.target.closest(".eye");
    if (eye) {
      var input = $(eye.dataset.for);
      input.type = input.type === "password" ? "text" : "password";
      eye.textContent = input.type === "password" ? "Hiện" : "Ẩn";
    }
  });
  $("pw").addEventListener("keydown", function (e) { if (e.key === "Enter") login(); });
  $("b-login").onclick = login;
  $("b-logout").onclick = function () { logout(false); };
  $("b-ota").onclick = ota;
  $("b-reboot").onclick = reboot;

  refresh();
  setInterval(refresh, 1000);
  $("b-adc-reset").addEventListener("click", function () { adcSess = []; refresh(); });
})();