/* ===== Trang nap firmware / trang thai gateway =====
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
    $("clock").textContent = s.time || "chưa có giờ";

    var n = s.net || {};
    $("s-net").innerHTML = dot(n.online, n.online ? "Đã kết nối (" + dur(n.since) + ")"
                                                  : "Mất kết nối (" + dur(n.since) + ")");
    $("s-ip").textContent = n.ip || "—";
    $("s-rssi").textContent = n.rssi > 0 && n.rssi < 99 ? n.rssi + "/31 (" + (-113 + 2 * n.rssi) + " dBm)" : "—";
    $("s-op").textContent = n.op || "—";
    $("s-imei").textContent = n.imei || "—";
    $("s-iccid").textContent = n.iccid || "—";

    $("s-heap").textContent = "RAM " + size(s.heap || 0) + " · PSRAM " + size(s.psram || 0);
    $("s-up").textContent = dur(s.uptime || 0);
    $("s-part").textContent = s.part || "—";
    $("s-build").textContent = (s.build || "") + " · IDF " + (s.idf || "");

    showBoards(s.boards || {});

    var c = s.cloud;
    if (c) {
      var t = c.connected ? "Đã kết nối (" + dur(c.since) + ") · " + (c.sent || 0) + " gói"
                          : (c.since ? "Mất kết nối (" + dur(c.since) + ")" : "Chưa kết nối");
      $("s-cloud").innerHTML = dot(c.connected, t);
      $("s-cloud").title = (c.broker || "") + "  " + (c.topic || "") + "/#";
    }
  }

  /* Trang thai 1 mach do: dang ket noi / mat ket noi bao lau / chua tung tra loi */
  function link(b) {
    if (!b) return "—";
    if (b.online) return dot(true, "Đang kết nối");
    if (!b.seen) return dot(false, "Chưa trả lời lần nào");
    return dot(false, "Mất kết nối (" + dur(b.ago || 0) + " trước)");
  }

  function showBoards(bd) {
    var sa = bd.sa500 || [];
    $("b-sa1").innerHTML = link(sa[0]);
    $("b-sa2").innerHTML = link(sa[1]);
    var om = bd.om;
    $("b-om").innerHTML = link(om);
    function tx(on) {
      if (!om || !om.seen) return "—";
      var t = on ? "LED ON" : "LED OFF";
      if (!om.online) t += " (giá trị cuối)";
      return dot(on, t);
    }
    $("b-tx1").innerHTML = tx(om && om.tx1);
    $("b-tx2").innerHTML = tx(om && om.tx2);
    function sw(on) {
      if (!om || !om.seen) return "—";
      var t = on ? "ВКЛ." : "ОТКЛ.";
      if (!om.online) t += " (giá trị cuối)";
      return dot(on, t);
    }
    $("b-net1").innerHTML = sw(om && om.net1);
    $("b-net2").innerHTML = sw(om && om.net2);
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
        $("msg").className = "msg";
      })
      .catch(function () { b.disabled = false; showMsg("err", "Không liên lạc được với gateway", "Thử lại."); });
  }

  function logout(expired) {
    token = "";
    $("c-login").hidden = false;
    $("c-ota").hidden = true;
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
          showMsg("ok", "Gateway đã chạy firmware mới", "FW " + s.fw + " · phân vùng " + s.part);
          logout(false);
          return;
        }
        next();
      }).catch(next);
    }
    function next() {
      if (Date.now() - t0 > 90000) {
        otaBusy = false;
        showMsg("err", "Chưa thấy gateway khởi động lại",
                "Kết nối lại WiFi của gateway rồi tải lại trang để kiểm tra phiên bản.");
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
    showMsg("inf", "Đang nạp " + f.name + " (" + size(f.size) + ")", "Giữ điện thoại / máy tính ở gần, không tắt nguồn gateway.");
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
      showMsg("inf", "Nạp xong", "Gateway đang khởi động lại, chờ khoảng 30 giây. Nếu điện thoại rớt WiFi của gateway, kết nối lại.");
      waitReboot(oldBuild);
    };
    x.onerror = x.ontimeout = function () { fail("Mất kết nối với gateway trong lúc nạp. Thử lại."); };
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
      setTimeout(function () { b.textContent = "Khởi động lại gateway"; }, 4000);
      return;
    }
    rebootArmed = 0;
    b.textContent = "Khởi động lại gateway";
    api("/api/reboot", {}).then(function () {
      showMsg("inf", "Gateway đang khởi động lại", "Chờ khoảng 30 giây rồi tải lại trang.");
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
  setInterval(refresh, 5000);
})();