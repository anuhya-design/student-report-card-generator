(() => {
  "use strict";

  const $ = (selector, root = document) => root.querySelector(selector);
  const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];
  const state = {
    token: sessionStorage.getItem("northstar-token") || "",
    user: null,
    page: "dashboard",
    pageNumber: 1,
    activeReport: null,
    activeExam: "overall",
    students: [],
    marks: [],
    reports: [],
    subjects: [],
    classes: [],
    exams: [],
    search: "",
    isCollapsed: localStorage.getItem("northstar-sidebar") === "collapsed"
  };
  const roleNav = {
    Admin: [
      ["dashboard", "Overview", "◫"], ["students", "Students", "♙"], ["marks", "Marks entry", "▦"],
      ["reports", "Report cards", "▤"], ["subjects", "Subjects", "◈"], ["teachers", "Teachers", "♧"],
      ["imports", "Import data", "⇧"], ["activity", "Activity log", "◷"], ["settings", "Settings", "⚙"]
    ],
    "Class Teacher": [
      ["dashboard", "Overview", "◫"], ["students", "My students", "♙"], ["marks", "Marks entry", "▦"],
      ["reports", "Report cards", "▤"], ["imports", "Import data", "⇧"]
    ],
    "Subject Teacher": [
      ["marks", "Marks entry", "▦"], ["students", "Students", "♙"]
    ],
    Student: [["my-reports", "My report cards", "▤"]]
  };
  const titles = {
    dashboard: "Overview", students: "Students", marks: "Marks entry", reports: "Report cards",
    subjects: "Subjects", teachers: "Teachers", imports: "Import data", activity: "Activity log",
    settings: "Settings", "my-reports": "My report cards"
  };
  const gradeColors = ["#6c60d6", "#7d71dc", "#8c82df", "#18a999", "#4aa9a2", "#e5a645", "#dc6472"];

  function esc(value) {
    return String(value ?? "").replace(/[&<>"']/g, (character) => ({
      "&": "&amp;", "<": "&lt;", ">": "&gt;", "\"": "&quot;", "'": "&#39;"
    })[character]);
  }
  function initials(value) {
    const parts = String(value || "").trim().split(/\s+/).filter(Boolean);
    const second = parts[1] || "";
    const secondInitial = /^\d+$/.test(second) ? String(Number(second))[0] : second[0];
    return `${parts[0]?.[0] || ""}${secondInitial || ""}`.toUpperCase() || "N";
  }
  function percent(value) {
    const number = Number(value);
    return Number.isFinite(number) ? `${number.toFixed(2)}%` : "—";
  }
  function dateLabel() {
    return new Intl.DateTimeFormat(undefined, { weekday: "long", month: "long", day: "numeric" }).format(new Date());
  }
  function toast(message, type = "success") {
    const item = document.createElement("div");
    item.className = `toast ${type === "error" ? "error" : ""}`;
    item.innerHTML = `<span class="toast-mark">${type === "error" ? "!" : "✓"}</span><span>${esc(message)}</span>`;
    $("#toast-region").append(item);
    window.setTimeout(() => item.remove(), 3900);
  }

  async function api(path, options = {}) {
    const headers = { Accept: "application/json" };
    if (state.token) headers.Authorization = `Bearer ${state.token}`;
    if (options.body !== undefined) headers["Content-Type"] = "application/json";
    let response;
    try {
      response = await fetch(path, {
        method: options.method || "GET",
        headers,
        body: options.body === undefined ? undefined : JSON.stringify(options.body)
      });
    } catch {
      throw new Error("Cannot reach the school server. Check that the local app is running.");
    }
    const contentType = response.headers.get("content-type") || "";
    const data = contentType.includes("application/json") ? await response.json() : await response.text();
    if (!response.ok) {
      if (response.status === 401 && state.token && path !== "/api/login") {
        state.token = "";
        state.user = null;
        sessionStorage.removeItem("northstar-token");
        showLogin();
      }
      const message = data && typeof data === "object" ? data.error : data;
      throw new Error(message || `Request failed (${response.status}).`);
    }
    return data;
  }

  function applyTheme(theme) {
    document.documentElement.dataset.theme = theme;
    localStorage.setItem("northstar-theme", theme);
    $$(".theme-toggle").forEach((button) => {
      button.setAttribute("aria-label", theme === "dark" ? "Switch to light theme" : "Switch to dark theme");
    });
  }

  async function editStudentModal(id) {
    const student = state.students.find((item) => item.studentId === id);
    if (!student) return toast("Student was not found.", "error");
    await loadReferenceData();
    openModal("Edit student details", `Update the record for ${student.name}.`, `
    <form id="student-form" class="form-grid"><label class="control-label">Student ID<input class="input" value="${esc(id)}" disabled></label>
    <label class="control-label">Full name<input class="input" name="name" value="${esc(student.name)}" required></label>
    <label class="control-label">Roll number<input class="input" name="rollNumber" value="${esc(student.rollNumber)}" required></label>
    <label class="control-label">Class / section<select class="select" name="className" required>${state.classes.map((item) => `<option ${item.className === student.className ? "selected" : ""}>${esc(item.className)}</option>`).join("")}</select></label>
    <label class="control-label full">Date of birth<input class="input" type="date" name="dateOfBirth" value="${esc(student.dateOfBirth)}" required></label></form>`, "Save changes", async () => {
    const form = $("#student-form");
    if (!form.reportValidity()) return false;
    const fields = Object.fromEntries(new FormData(form).entries());
    await api(`/api/students/${encodeURIComponent(id)}`, { method: "PUT", body: fields });
    toast("Student details updated.");
    await navigate("students");
    return true;
    });
  }

  function deleteStudent(id) {
    const student = state.students.find((item) => item.studentId === id);
    if (!student) return toast("Student was not found.", "error");
    confirmModal("Remove student?", `${student.name} and the student's associated marks and reports will be removed.`,
    "This change cannot be undone.", async () => {
      await api(`/api/students/${encodeURIComponent(id)}`, { method: "DELETE" });
      toast("Student record removed.");
      await navigate("students");
      return true;
    });
  }

  function renderDemoCredentials() {
    const credentials = [
      ["School administrator", "ADM-001", "admin123"],
      ["Class teacher · Grade 10-A", "TCH-1001", "class123"],
      ["Class teacher · Grade 10-B", "TCH-1002", "class456"],
      ["Maths teacher", "TCH-1003", "subject1123"],
      ["English teacher", "TCH-1004", "subject2123"],
      ["Science teacher", "TCH-1005", "subject3123"],
      ["History teacher", "TCH-1006", "subject4123"],
      ["Computer Science teacher", "TCH-1007", "subject5123"],
      ["Geography teacher", "TCH-1008", "subject6123"]
    ];
    for (let index = 1; index <= 30; index += 1) {
      credentials.push([`Student ${String(index).padStart(2, "0")}`, `STU-${2000 + index}`, `student${index}123`]);
    }
    $("#demo-credentials").innerHTML = credentials.map(([label, id, password]) =>
      `<div class="credential"><strong>${esc(label)}</strong><span>${esc(id)} · ${esc(password)}</span></div>`
    ).join("");
  }

  function showLogin() {
    $("#workspace").classList.add("hidden");
    $("#login-view").classList.remove("hidden");
    $("#login-password").value = "";
    $("#login-error").textContent = "";
  }

  function renderShell() {
    $("#login-view").classList.add("hidden");
    $("#workspace").classList.remove("hidden");
    $("#workspace").classList.toggle("sidebar-collapsed", state.isCollapsed);
    $("#sidebar-user").innerHTML = `<span class="avatar">${esc(initials(state.user.name))}</span>
      <span class="user-copy"><strong>${esc(state.user.name)}</strong><span>${esc(state.user.role)}</span></span>
      <button class="user-menu-button" data-action="user-menu" aria-label="User menu">···</button>`;
    $("#top-user").textContent = initials(state.user.name);
    $("#main-nav").innerHTML = (roleNav[state.user.role] || []).map(([id, label, icon]) =>
      `<button class="nav-item ${state.page === id ? "active" : ""}" data-page="${id}" aria-current="${state.page === id ? "page" : "false"}"><span class="nav-icon" aria-hidden="true">${icon}</span><span>${esc(label)}</span></button>`
    ).join("");
    updateBreadcrumb();
  }

  function updateBreadcrumb() {
    const title = titles[state.page] || state.page;
    $("#breadcrumb").innerHTML = `<span>Workspace</span><b>/</b><strong>${esc(title)}</strong>`;
  }

  async function signIn(id, password) {
    const error = $("#login-error");
    error.textContent = "";
    const button = $(".login-submit");
    button.disabled = true;
    button.innerHTML = "<span>Opening your workspace…</span>";
    try {
      const result = await api("/api/login", { method: "POST", body: { id, password } });
      state.token = result.token;
      state.user = result.user;
      sessionStorage.setItem("northstar-token", state.token);
      state.page = state.user.role === "Student" ? "my-reports" :
        state.user.role === "Subject Teacher" ? "marks" : "dashboard";
      renderShell();
      await navigate(state.page);
    } catch (reason) {
      error.textContent = reason.message;
    } finally {
      button.disabled = false;
      button.innerHTML = "<span>Continue to your workspace</span><span aria-hidden=\"true\">↗</span>";
    }
  }

  async function signOut() {
    try { await api("/api/logout", { method: "POST" }); } catch { /* Local sign-out still clears this browser session. */ }
    state.token = "";
    state.user = null;
    sessionStorage.removeItem("northstar-token");
    $("#modal-root").replaceChildren();
    showLogin();
  }

  function loadingPage() {
    $("#page-content").innerHTML = `<div class="page-heading"><div><div class="skeleton" style="width:118px;height:9px"></div><div class="skeleton" style="width:220px;height:28px;margin-top:12px"></div></div></div>
      <div class="stats-grid">${Array.from({ length: 4 }, () => `<div class="stat-card"><div class="skeleton" style="width:85px;height:10px"></div><div class="skeleton" style="width:72px;height:29px;margin-top:19px"></div></div>`).join("")}</div>
      <div class="dashboard-grid"><div class="card" style="height:280px"></div><div class="card" style="height:280px"></div></div>`;
  }

  async function navigate(page) {
    const valid = (roleNav[state.user?.role] || []).some(([id]) => id === page);
    if (!valid) page = state.user?.role === "Student" ? "my-reports" :
      state.user?.role === "Subject Teacher" ? "marks" : "dashboard";
    state.page = page;
    state.pageNumber = 1;
    $("#workspace").classList.remove("mobile-nav-open");
    renderShell();
    loadingPage();
    $("#page-content").focus({ preventScroll: true });
    try {
      const renderers = {
        dashboard: renderDashboard, students: renderStudents, marks: renderMarks,
        reports: renderReports, subjects: renderSubjects, teachers: renderTeachers,
        imports: renderImports, activity: renderActivity, settings: renderSettings,
        "my-reports": renderMyReports
      };
      await renderers[page]();
    } catch (reason) {
      renderError(reason.message);
    }
  }

  function renderError(message) {
    $("#page-content").innerHTML = `<div class="empty-state card"><span class="empty-icon">!</span><strong>We couldn’t load this view</strong><p>${esc(message)}</p><button class="button button-secondary button-small" data-action="retry">Try again</button></div>`;
  }

  function statCard(label, value, icon, color, soft, note, id) {
    return `<article class="stat-card" style="--stat-color:${color};--stat-soft:${soft}">
      <div class="stat-top"><span>${esc(label)}</span><span class="stat-icon">${icon}</span></div>
      <strong class="stat-value" data-count="${esc(value)}" id="${id}">${esc(value)}</strong>
      <div class="stat-meta">${esc(note)}</div></article>`;
  }

  function countUp() {
    $$(".stat-value[data-count]").forEach((element) => {
      const target = Number(element.dataset.count);
      if (!Number.isFinite(target)) return;
      const suffix = element.textContent.includes("%") ? "%" : "";
      const decimals = suffix ? 2 : 0;
      const start = performance.now();
      const draw = (now) => {
        const progress = Math.min(1, (now - start) / 750);
        const eased = 1 - (1 - progress) ** 3;
        const value = target * eased;
        element.textContent = `${decimals ? value.toFixed(decimals) : Math.round(value)}${suffix}`;
        if (progress < 1) requestAnimationFrame(draw);
      };
      requestAnimationFrame(draw);
    });
  }

  async function loadReferenceData() {
    const [classes, exams] = await Promise.all([api("/api/classes"), api("/api/exams")]);
    state.classes = classes;
    state.exams = exams;
  }

  async function renderDashboard() {
    if (state.user.role === "Student") return renderMyReports();
    if (state.user.role === "Subject Teacher") return renderSubjectTeacherDashboard();
    await loadReferenceData();
    const classParam = state.user.role === "Class Teacher" ? `&className=${encodeURIComponent(state.user.className)}` : "";
    const stats = await api(`/api/dashboard/stats?examId=overall${classParam}`);
    const trend = await Promise.all(state.exams.map((exam) =>
      api(`/api/dashboard/stats?examId=${encodeURIComponent(exam.examId)}${classParam}`)
        .then((result) => ({ label: exam.examName, value: result.classAverage }))
    ));
    const maxScore = stats.topScorer?.percentage || 0;
    const displayName = state.user.role === "Admin" ? "Administrator" : state.user.name.split(" ")[0];
    $("#page-content").innerHTML = `
      <div class="welcome-strip"><div><span class="eyebrow">${state.user.role === "Admin" ? "SCHOOL OVERVIEW" : "YOUR CLASSROOM"}</span>
      <h1>Good ${greeting()}, ${esc(displayName)} <span aria-hidden="true">✦</span></h1>
      <p>Here’s the latest snapshot of your students’ progress.</p>${stats.message ? `<p class="section-caption" role="status">${esc(stats.message)}</p>` : ""}</div><div class="date-chip"><span>◷</span>${esc(dateLabel())}</div></div>
      <div class="stats-grid">
        ${statCard("Total students", stats.totalStudents, "♙", "#6558d9", "#f0eeff", "Across your learning community", "stat-total")}
        ${statCard("Pass percentage", `${Number(stats.passPercentage || 0).toFixed(2)}%`, "↗", "#18a999", "#e7f7f4", `${stats.passCount || 0} students passing`, "stat-pass")}
        ${statCard("Class average", `${Number(stats.classAverage || 0).toFixed(2)}%`, "◌", "#4381dc", "#edf4ff", "Weighted overall performance", "stat-average")}
        ${statCard("Top scorer", `${Number(maxScore).toFixed(2)}%`, "✦", "#e8a23a", "#fff6e8", stats.topScorer ? esc(stats.topScorer.studentName) : "Awaiting reports", "stat-top-score")}
      </div>
      <div class="dashboard-grid">
        <section class="card"><div class="card-head"><div><h2 class="section-title">Performance over time</h2><p class="section-caption">Average percentage by examination</p></div><span class="badge badge-role">Class trend</span></div>
          <div class="card-body chart-area" id="trend-chart">${lineChart(trend)}</div></section>
        <section class="card"><div class="card-head"><div><h2 class="section-title">Pass &amp; fail rate</h2><p class="section-caption">Student outcome distribution</p></div></div>
          <div class="card-body"><div class="donut-wrap"><div class="donut-holder">${donutChart(stats.passCount || 0, stats.failCount || 0)}<div class="donut-center"><strong>${Number(stats.passPercentage || 0).toFixed(0)}%</strong><span>passing</span></div></div>
          <div class="legend"><div class="legend-row"><i class="legend-dot"></i>Pass <strong>${stats.passCount || 0}</strong></div><div class="legend-row"><i class="legend-dot fail"></i>Needs support <strong>${stats.failCount || 0}</strong></div></div></div></div></section>
      </div>
      <div class="dashboard-grid equal">
        <section class="card"><div class="card-head"><div><h2 class="section-title">Grade distribution</h2><p class="section-caption">A view of achievement across grades</p></div></div><div class="card-body"><div class="grade-bars">${gradeBars(stats.gradeDistribution || {})}</div></div></section>
        <section class="card"><div class="card-head"><div><h2 class="section-title">Subject averages</h2><p class="section-caption">Weighted overall · out of 100</p></div></div><div class="card-body chart-area">${subjectBars(stats.subjectAverages || [])}</div></section>
      </div>
      <div class="dashboard-grid equal">
        <section class="card"><div class="card-head"><div><h2 class="section-title">Leading the way</h2><p class="section-caption">Top performers this year</p></div><button class="link-button" data-page="reports">View reports ↗</button></div><div class="card-body">${rankList(stats.topFive || [])}</div></section>
        <section class="card"><div class="card-head"><div><h2 class="section-title">Room to grow</h2><p class="section-caption">Students who may need extra support</p></div><button class="link-button" data-page="students">View students ↗</button></div><div class="card-body">${rankList((stats.bottomFive || []).slice().reverse(), true)}</div></section>
      </div>`;
    countUp();
  }

  function greeting() {
    const hour = new Date().getHours();
    return hour < 12 ? "morning" : hour < 17 ? "afternoon" : "evening";
  }

  function lineChart(points) {
    if (!points.length) return emptyInline("No exam data yet", "Add exam marks to see progress trends.");
    const width = 560; const height = 190; const left = 34; const right = 18; const top = 14; const bottom = 32;
    const max = Math.max(100, ...points.map((point) => Number(point.value) || 0));
    const x = (index) => points.length === 1 ? width / 2 : left + index * (width - left - right) / (points.length - 1);
    const y = (value) => top + (height - top - bottom) * (1 - (Number(value) || 0) / max);
    const path = points.map((point, index) => `${index ? "L" : "M"}${x(index)} ${y(point.value)}`).join(" ");
    const area = `${path} L${x(points.length - 1)} ${height - bottom} L${x(0)} ${height - bottom} Z`;
    return `<svg class="chart-svg" viewBox="0 0 ${width} ${height}" role="img" aria-label="Performance trend line chart">
      ${[0, 1, 2, 3].map((step) => {
        const yy = top + step * (height - top - bottom) / 3;
        return `<line class="chart-grid" x1="${left}" y1="${yy}" x2="${width - right}" y2="${yy}"/><text class="chart-label" x="0" y="${yy + 3}">${Math.round(max * (1 - step / 3))}%</text>`;
      }).join("")}
      <path d="${area}" fill="url(#chartGradient)" opacity=".15"></path><defs><linearGradient id="chartGradient" x1="0" x2="0" y1="0" y2="1"><stop offset="0" stop-color="#6558d9"/><stop offset="1" stop-color="#6558d9" stop-opacity="0"/></linearGradient></defs>
      <path class="chart-line" d="${path}"/>
      ${points.map((point, index) => `<circle class="chart-point" cx="${x(index)}" cy="${y(point.value)}" r="4"><title>${esc(point.label)}: ${Number(point.value).toFixed(2)}%</title></circle>
      <text class="chart-label" x="${x(index)}" y="${height - 8}" text-anchor="middle">${esc(point.label)}</text>`).join("")}
      </svg>`;
  }

  function donutChart(pass, fail) {
    const total = pass + fail || 1; const circumference = 326.7; const passLength = circumference * pass / total;
    const failLength = circumference * fail / total;
    return `<svg class="donut" viewBox="0 0 120 120" aria-hidden="true"><circle class="donut-track" cx="60" cy="60" r="52"/>
      <circle class="donut-progress" cx="60" cy="60" r="52" stroke-dasharray="${passLength} ${circumference - passLength}" stroke-dashoffset="0"/>
      <circle class="donut-fail" cx="60" cy="60" r="52" stroke-dasharray="${failLength} ${circumference - failLength}" stroke-dashoffset="${-passLength}"/></svg>`;
  }

  function gradeBars(distribution) {
    const scale = ["A+", "A", "B+", "B", "C", "D", "F"];
    const highest = Math.max(1, ...scale.map((grade) => Number(distribution[grade]) || 0));
    return scale.map((grade, index) => `<div class="grade-row"><span class="grade-label">${grade}</span>
      <div class="grade-track"><div class="grade-fill" style="width:${(Number(distribution[grade]) || 0) / highest * 100}%;background:${gradeColors[index]}"></div></div>
      <span class="grade-count">${Number(distribution[grade]) || 0}</span></div>`).join("");
  }

  function subjectBars(subjects) {
    if (!subjects.length) return emptyInline("No subject data yet", "Subject averages appear once reports are generated.");
    const rows = subjects.map((item, index) => {
      const width = Math.max(0, Math.min(100, Number(item.average) || 0));
      const y = 17 + index * 36;
      return `<text class="chart-label" x="0" y="${y + 10}">${esc(item.subjectName)}</text>
        <rect class="bar-track" x="120" y="${y}" width="355" height="13" rx="6"/>
        <rect x="120" y="${y}" width="${width * 3.55}" height="13" rx="6" fill="${gradeColors[index % gradeColors.length]}"><title>${width.toFixed(2)}%</title></rect>
        <text class="chart-label" x="490" y="${y + 10}">${width.toFixed(0)}%</text>`;
    }).join("");
    return `<svg class="chart-svg" viewBox="0 0 530 ${Math.max(125, subjects.length * 36 + 8)}" role="img" aria-label="Subject average bar chart">${rows}</svg>`;
  }

  function rankList(rows, reverse = false) {
    if (!rows.length) return emptyInline("No results yet", "Student rankings will appear when reports are available.");
    return `<div class="rank-list">${rows.slice(0, 5).map((row, index) => `<div class="rank-row">
      <span class="rank-number">${reverse ? "↘" : index + 1}</span><span class="student-avatar">${esc(initials(row.studentName))}</span>
      <span class="rank-copy"><strong>${esc(row.studentName)}</strong><span>${esc(row.className)} · ${esc(row.grade)}</span></span>
      <strong class="rank-score">${Number(row.percentage).toFixed(2)}%</strong></div>`).join("")}</div>`;
  }

  function emptyInline(title, description) {
    return `<div class="empty-state"><span class="empty-icon">◌</span><strong>${esc(title)}</strong><p>${esc(description)}</p></div>`;
  }

  async function renderSubjectTeacherDashboard() {
    await loadReferenceData();
    const [students, marks, subjects] = await Promise.all([api("/api/students"), api("/api/marks"), api("/api/subjects")]);
    const subject = subjects.find((item) => item.subjectName === state.user.subject);
    const ownMarks = marks.filter((mark) => mark.subjectId === subject?.subjectId);
    const average = ownMarks.length ? ownMarks.reduce((sum, item) => sum + Number(item.marksObtained), 0) / ownMarks.length : 0;
    $("#page-content").innerHTML = `<div class="welcome-strip"><div><span class="eyebrow">SUBJECT WORKSPACE</span><h1>Welcome, ${esc(state.user.name.split(" ")[0])} <span aria-hidden="true">✦</span></h1><p>Your ${esc(state.user.subject || "subject")} classes, all in one place.</p></div><div class="date-chip">◷ ${esc(dateLabel())}</div></div>
      <div class="stats-grid">${statCard("Students", students.length, "♙", "#6558d9", "#f0eeff", "Across all classes", "subject-students")}
      ${statCard("Marks recorded", ownMarks.length, "▦", "#18a999", "#e7f7f4", "Your assigned subject", "subject-marks")}
      ${statCard("Average mark", `${average.toFixed(2)}%`, "◌", "#4381dc", "#edf4ff", "Across entered scores", "subject-average")}
      ${statCard("Your subject", state.user.subject || "—", "◈", "#e8a23a", "#fff6e8", "Marks access is restricted", "subject-name")}</div>
      <section class="card"><div class="card-head"><div><h2 class="section-title">Your markbook</h2><p class="section-caption">Enter and review marks for your assigned subject.</p></div><button class="button button-primary button-small" data-page="marks">Open marks entry ↗</button></div>
      <div class="card-body">${ownMarks.length ? `<div class="grid-hint"><span class="badge badge-role">${esc(state.user.subject)}</span> Your subject access is protected by your teacher role.</div>` : emptyInline("Ready for your first marks", "Choose an examination and start entering marks.")}</div></section>`;
    countUp();
  }

  function pageHeader(eyebrow, title, description, actions = "") {
    return `<div class="page-heading"><div><span class="eyebrow">${esc(eyebrow)}</span><h1>${esc(title)}</h1><p>${esc(description)}</p></div><div class="heading-actions">${actions}</div></div>`;
  }

  async function renderStudents() {
    const [students, classes] = await Promise.all([api("/api/students"), api("/api/classes")]);
    state.students = students;
    state.classes = classes;
    const canAdd = ["Admin", "Class Teacher"].includes(state.user.role);
    const classFilter = state.user.role === "Admin" ? `<select class="tool-select" id="student-class-filter" aria-label="Filter by class"><option value="">All classes</option>${classes.map((item) => `<option>${esc(item.className)}</option>`).join("")}</select>` : "";
    const actions = canAdd ? `<button class="button button-primary button-small" data-action="add-student"><span>＋</span> Add student</button>` : "";
    $("#page-content").innerHTML = `${pageHeader("LEARNING COMMUNITY", "Students", `${students.length} student${students.length === 1 ? "" : "s"} in your view`, actions)}
      <section class="card"><div class="table-toolbar"><div class="table-toolbar-left"><input class="table-search" id="table-search" type="search" placeholder="Search by name, ID, or class…" aria-label="Search students">${classFilter}</div>
      <div class="table-toolbar-right"><span class="section-caption">Sorted by name</span></div></div>
      <div id="student-table"></div><div class="pagination" id="student-pagination"></div></section>`;
    renderStudentRows();
    $("#table-search").addEventListener("input", () => { state.pageNumber = 1; renderStudentRows(); });
    $("#student-class-filter")?.addEventListener("change", () => { state.pageNumber = 1; renderStudentRows(); });
  }

  function renderStudentRows() {
    const query = ($("#table-search")?.value || "").trim().toLowerCase();
    const className = $("#student-class-filter")?.value || "";
    const filtered = state.students.filter((student) =>
      (!className || student.className === className) &&
      `${student.name} ${student.studentId} ${student.rollNumber} ${student.className}`.toLowerCase().includes(query)
    ).sort((a, b) => a.name.localeCompare(b.name));
    const perPage = 10;
    const maxPage = Math.max(1, Math.ceil(filtered.length / perPage));
    state.pageNumber = Math.min(state.pageNumber, maxPage);
    const start = (state.pageNumber - 1) * perPage;
    const pageRows = filtered.slice(start, start + perPage);
    $("#student-table").innerHTML = pageRows.length ? `<div class="table-wrap"><table><thead><tr><th>Student</th><th>Student ID</th><th>Roll no.</th><th>Class / section</th><th>Date of birth</th><th></th></tr></thead><tbody>
      ${pageRows.map((student) => `<tr><td><div class="student-cell"><span class="student-avatar">${esc(initials(student.name))}</span><span class="table-primary">${esc(student.name)}</span></div></td>
      <td>${esc(student.studentId)}</td><td>${esc(student.rollNumber)}</td><td>${esc(student.className)}</td><td>${esc(student.dateOfBirth || "—")}</td>
      <td>${["Admin", "Class Teacher"].includes(state.user.role) ? `<button class="link-button" data-action="edit-student" data-id="${esc(student.studentId)}">Edit</button><button class="link-button" data-action="delete-student" data-id="${esc(student.studentId)}">Remove</button>` : ""}
      <button class="link-button" data-action="student-reports" data-id="${esc(student.studentId)}">Profile ↗</button></td></tr>`).join("")}</tbody></table></div>` :
      `<div class="empty-state"><span class="empty-icon">♙</span><strong>No students match this view</strong><p>Try another search or add a student to your class.</p></div>`;
    $("#student-pagination").innerHTML = `<span>Showing ${filtered.length ? start + 1 : 0}–${Math.min(start + perPage, filtered.length)} of ${filtered.length} students</span>
      <span class="pagination-actions"><button class="page-number" data-action="student-page" data-page-number="${Math.max(1, state.pageNumber - 1)}" aria-label="Previous page">‹</button>
      <button class="page-number active">${state.pageNumber}</button><button class="page-number" data-action="student-page" data-page-number="${Math.min(maxPage, state.pageNumber + 1)}" aria-label="Next page">›</button></span>`;
  }

  async function renderMarks() {
    await loadReferenceData();
    const [students, subjects, marks] = await Promise.all([api("/api/students"), api("/api/subjects"), api("/api/marks")]);
    state.students = students;
    state.subjects = subjects;
    const availableSubjects = state.user.role === "Subject Teacher"
      ? subjects.filter((item) => item.subjectName === state.user.subject) : subjects;
    if (!availableSubjects.length) throw new Error("No subject is assigned to this teacher.");
    const exam = state.exams.find((item) => item.examId === state.activeExam) || state.exams[0];
    const selectedSubject = availableSubjects.find((item) => item.subjectId === state.selectedSubject) || availableSubjects[0];
    state.selectedSubject = selectedSubject.subjectId;
    state.activeExam = exam?.examId || "overall";
    const classes = state.user.role === "Admin" ? `<select class="tool-select" id="marks-class"><option value="">All classes</option>${state.classes.map((item) => `<option>${esc(item.className)}</option>`).join("")}</select>` : "";
    $("#page-content").innerHTML = `${pageHeader("ASSESSMENT", "Marks entry", "A calm, focused space to keep your class marks up to date.", `<button class="button button-secondary button-small" data-action="marks-refresh">↻ Refresh</button>`)}
      <section class="card"><div class="table-toolbar"><div class="table-toolbar-left"><label class="control-label">Examination<select class="tool-select" id="marks-exam">${state.exams.map((item) => `<option value="${esc(item.examId)}" ${exam?.examId === item.examId ? "selected" : ""}>${esc(item.examName)}</option>`).join("")}</select></label>
      <label class="control-label">Subject<select class="tool-select" id="marks-subject">${availableSubjects.map((item) => `<option value="${esc(item.subjectId)}" ${item.subjectId === selectedSubject.subjectId ? "selected" : ""}>${esc(item.subjectName)}</option>`).join("")}</select></label>${classes}</div>
      <div class="table-toolbar-right"><span class="grid-hint"><kbd>↑</kbd><kbd>↓</kbd> move · <kbd>Enter</kbd> next</span><button class="button button-primary button-small" data-action="save-marks">Save changes</button></div></div>
      <div class="card-body"><div class="marks-grid" id="marks-grid"><table><thead><tr><th>Student</th><th>Student ID</th><th>Class</th><th>Marks obtained</th><th>Maximum</th><th>Status</th></tr></thead><tbody>
      ${renderMarksRows(students, marks, selectedSubject, exam)}</tbody></table></div>
      <p class="section-caption">Changes are validated live and saved to the local school record. Passing mark: ${Number(selectedSubject.passingMarks).toFixed(0)} / ${Number(selectedSubject.maxMarks).toFixed(0)}.</p></div></section>`;
    $("#marks-exam").addEventListener("change", async (event) => { state.activeExam = event.target.value; await renderMarks(); });
    $("#marks-subject").addEventListener("change", async (event) => { state.selectedSubject = event.target.value; await renderMarks(); });
    $("#marks-class")?.addEventListener("change", () => {
      const selectedClass = $("#marks-class").value;
      const filtered = selectedClass ? students.filter((student) => student.className === selectedClass) : students;
      $("#marks-grid tbody").innerHTML = renderMarksRows(filtered, marks, selectedSubject, exam);
    });
    $("#marks-grid").addEventListener("input", validateMarkInput);
    $("#marks-grid").addEventListener("keydown", handleGridKeys);
  }

  function renderMarksRows(students, marks, subject, exam) {
    return students.map((student) => {
      const mark = marks.find((item) => item.studentId === student.studentId &&
        item.subjectId === subject.subjectId && item.examId === exam?.examId);
      const value = mark ? Number(mark.marksObtained) : "";
      const pass = value !== "" && value >= Number(subject.passingMarks);
      return `<tr><td><div class="student-cell"><span class="student-avatar">${esc(initials(student.name))}</span><span class="table-primary">${esc(student.name)}</span></div></td>
        <td>${esc(student.studentId)}</td><td>${esc(student.className)}</td><td><div class="input-cell"><input class="marks-input" type="number" inputmode="decimal" min="0" max="${Number(subject.maxMarks)}" step="0.01" value="${esc(value)}" data-student-id="${esc(student.studentId)}" aria-label="Marks for ${esc(student.name)}" placeholder="—"><span class="validation-message"></span></div></td>
        <td><span class="mark-range">/ ${Number(subject.maxMarks).toFixed(0)}</span></td><td><span class="mark-state">${value === "" ? `<span class="badge badge-unpublished">Not entered</span>` : pass ? `<span class="badge badge-pass">Pass</span>` : `<span class="badge badge-fail">Below pass mark</span>`}</span></td></tr>`;
    }).join("");
  }

  function validateMarkInput(event) {
    const input = event.target.closest(".marks-input");
    if (!input) return;
    const value = input.value === "" ? NaN : Number(input.value);
    const subject = state.subjects.find((item) => item.subjectId === $("#marks-subject").value);
    const valid = input.value === "" || (Number.isFinite(value) && value >= 0 && value <= Number(subject.maxMarks));
    input.classList.toggle("invalid", !valid);
    input.setAttribute("aria-invalid", String(!valid));
    input.parentElement.querySelector(".validation-message").textContent = valid ? "" : `Use 0–${subject.maxMarks}`;
    const stateLabel = input.closest("tr").querySelector(".mark-state");
    stateLabel.innerHTML = input.value === "" ? `<span class="badge badge-unpublished">Not entered</span>` :
      valid && value >= Number(subject.passingMarks) ? `<span class="badge badge-pass">Pass</span>` :
        valid ? `<span class="badge badge-fail">Below pass mark</span>` : "";
  }

  function handleGridKeys(event) {
    if (!event.target.matches(".marks-input")) return;
    const inputs = $$(".marks-input", $("#marks-grid"));
    const index = inputs.indexOf(event.target);
    let next = -1;
    if (event.key === "Enter" || event.key === "ArrowDown") next = index + 1;
    if (event.key === "ArrowUp") next = index - 1;
    if (next >= 0 && next < inputs.length) {
      event.preventDefault();
      inputs[next].focus();
      inputs[next].select();
    }
  }

  async function saveMarks() {
    const inputs = $$(".marks-input", $("#marks-grid"));
    const invalid = inputs.find((input) => input.classList.contains("invalid"));
    if (invalid) {
      invalid.focus();
      toast("Please correct the highlighted marks first.", "error");
      return;
    }
    const subjectId = $("#marks-subject").value;
    const examId = $("#marks-exam").value;
    const dirty = inputs.filter((input) => input.value.trim() !== "");
    if (!dirty.length) {
      toast("There are no marks to save.", "error");
      return;
    }
    try {
      await Promise.all(dirty.map((input) => api("/api/marks", {
        method: "POST",
        body: { studentId: input.dataset.studentId, subjectId, examId, marksObtained: Number(input.value) }
      })));
      toast(`${dirty.length} mark${dirty.length === 1 ? "" : "s"} saved successfully.`);
      await renderMarks();
    } catch (reason) {
      toast(reason.message, "error");
    }
  }

  async function renderReports() {
    await loadReferenceData();
    const [reports, classes, students, marks, subjects] = await Promise.all([
      api("/api/reports"), api("/api/classes"), api("/api/students"), api("/api/marks"), api("/api/subjects")
    ]);
    state.reports = reports;
    state.students = students;
    state.marks = marks;
    state.subjects = subjects;
    const selectedExam = state.activeExam === "overall" ? "overall" : state.activeExam;
    const filtered = reports.filter((report) => report.examId === selectedExam);
    const classFilter = state.user.role === "Admin" ? `<select class="tool-select" id="report-class"><option value="">All classes</option>${classes.map((item) => `<option>${esc(item.className)}</option>`).join("")}</select>` : "";
    const examName = selectedExam === "overall" ? "Weighted Overall" :
      state.exams.find((exam) => exam.examId === selectedExam)?.examName || selectedExam;
    const actions = `<button class="button button-secondary button-small" data-action="export-results">⇩ Export CSV</button>
      <button class="button button-secondary button-small" data-action="print-class">▣ Print whole class</button>
      ${["Admin", "Class Teacher"].includes(state.user.role) ? `<button class="button button-primary button-small" data-action="generate-reports">＋ Generate reports</button>` : ""}`;
    $("#page-content").innerHTML = `${pageHeader("STUDENT OUTCOMES", "Report cards", "A complete, thoughtful picture of achievement and growth.", actions)}
      <section class="card"><div class="table-toolbar"><div class="table-toolbar-left"><label class="control-label">Examination<select id="reports-exam" class="tool-select"><option value="overall">Weighted overall</option>${state.exams.map((exam) => `<option value="${esc(exam.examId)}" ${exam.examId === selectedExam ? "selected" : ""}>${esc(exam.examName)}</option>`).join("")}</select></label>${classFilter}</div>
      <div class="table-toolbar-right"><button class="button button-secondary button-small" data-action="toggle-publish" data-published="true">Publish ${esc(examName)}</button></div></div>
      <div id="reports-table"></div></section>`;
    renderReportRows(filtered);
    $("#reports-exam").addEventListener("change", async (event) => { state.activeExam = event.target.value; await renderReports(); });
    $("#report-class")?.addEventListener("change", () => renderReportRows(filtered));
  }

  function renderReportRows(reports) {
    const className = $("#report-class")?.value || "";
    const roster = state.students.filter((student) => !className || student.className === className);
    const byStudent = new Map(reports.map((report) => [report.studentId, report]));
    const scoped = roster.map((student) => ({ student, report: byStudent.get(student.studentId) }))
      .sort((a, b) => {
        const rankA = a.report ? Number(a.report.rank === "-" ? 9999 : a.report.rank) : 10000;
        const rankB = b.report ? Number(b.report.rank === "-" ? 9999 : b.report.rank) : 10000;
        return rankA - rankB || a.student.name.localeCompare(b.student.name);
      });
    const selectedExam = state.activeExam;
    const examName = selectedExam === "overall" ? "Weighted Overall" :
      state.exams.find((exam) => exam.examId === selectedExam)?.examName || selectedExam;
    const publishButton = $("[data-action='toggle-publish']");
    if (publishButton) {
      const reportsInScope = reports.filter((report) => !className || report.className === className);
      const anyPublished = reportsInScope.some((report) => report.published);
      publishButton.dataset.published = String(!anyPublished);
      publishButton.textContent = `${anyPublished ? "Unpublish" : "Publish"} ${examName}`;
    }
    $("#reports-table").innerHTML = scoped.length ? `<div class="table-wrap"><table><thead><tr><th>Student</th><th>Class</th><th>Total</th><th>Percentage</th><th>Grade</th><th>Result</th><th>Rank</th><th>${esc(examName)} status</th><th></th></tr></thead><tbody>
      ${scoped.map(({ student, report }) => {
        const hasMarks = hasMarksForAssessment(student.studentId, selectedExam);
        const status = report ? (report.published ? "Published" : "Draft") : hasMarks ? "Not generated" : "Marks not entered";
        const statusClass = report?.published ? "badge-published" : "badge-unpublished";
        return `<tr><td><div class="student-cell"><span class="student-avatar">${esc(initials(student.name))}</span><span class="table-primary">${esc(student.name)}</span></div></td>
        <td>${esc(student.className)}</td><td>${report ? `${Number(report.totalMarks).toFixed(0)} / ${Number(report.maxMarks).toFixed(0)}` : "—"}</td>
        <td class="table-primary">${report ? percent(report.percentage) : "—"}</td><td>${report ? `<span class="badge badge-role">${esc(report.grade)}</span>` : "—"}</td>
        <td>${report ? `<span class="badge ${report.result === "Pass" ? "badge-pass" : "badge-fail"}">${esc(report.result)}</span>` : "—"}</td>
        <td>${report ? esc(report.rank) : "—"}</td><td><span class="badge ${statusClass}">${status}</span></td>
        <td>${report ? `<button class="link-button" data-action="open-report" data-id="${esc(report.studentId)}" data-exam="${esc(report.examId)}">View ↗</button>` : "—"}</td></tr>`;
      }).join("")}</tbody></table></div>` :
      `<div class="empty-state"><span class="empty-icon">▤</span><strong>No students in this class</strong><p>Select a class with students to review report status.</p></div>`;
  }

  function hasMarksForAssessment(studentId, examId) {
    if (examId !== "overall") {
      return state.marks.some((mark) => mark.studentId === studentId && mark.examId === examId);
    }
    return state.exams.every((exam) => state.subjects.every((subject) =>
      state.marks.some((mark) => mark.studentId === studentId &&
        mark.examId === exam.examId && mark.subjectId === subject.subjectId)
    ));
  }

  function reportSheet(report, grades = []) {
    const subjects = report.subjects || [];
    const schoolName = report.schoolName || "Northstar Academy";
    const academicYear = report.academicYear || "2026–27";
    return `<article class="report-sheet"><header class="report-header"><div class="report-brand"><span class="report-brand-mark"><svg viewBox="0 0 32 32" aria-hidden="true"><path d="M16 2.8 19.3 13l10.1 3-10.1 3L16 29.2 12.7 19 2.6 16l10.1-3L16 2.8Z" fill="currentColor"/></svg></span>
      <div><h2>${esc(schoolName)}</h2><p>LEARN WITH PURPOSE · GROW WITH CONFIDENCE</p></div></div><div class="report-meta">ACADEMIC YEAR ${esc(academicYear)}<br>${esc(report.examName)}<br>OFFICIAL STUDENT RECORD</div></header>
      <h3 class="report-title">Student Progress Report</h3><p class="report-subtitle">A celebration of effort, achievement, and the next step forward.</p>
      <div class="report-student-details"><div class="report-detail"><span>Student name</span><strong>${esc(report.studentName)}</strong></div><div class="report-detail"><span>Student ID</span><strong>${esc(report.studentId)}</strong></div>
      <div class="report-detail"><span>Class / section</span><strong>${esc(report.className)}</strong></div><div class="report-detail"><span>Roll number</span><strong>${esc(report.rollNumber || "—")}</strong></div>
      <div class="report-detail"><span>Examination</span><strong>${esc(report.examName)}</strong></div><div class="report-detail"><span>Attendance</span><strong>${percent(report.attendancePercentage)}</strong></div></div>
      <div class="table-wrap"><table class="report-table"><thead><tr><th>Subject</th><th>Marks</th><th>Maximum</th><th>Progress</th><th>Result</th></tr></thead><tbody>
      ${subjects.map((subject) => `<tr><td>${esc(subject.subjectName)}</td><td>${Number(subject.marksObtained).toFixed(2)}</td><td>${Number(subject.maxMarks).toFixed(0)}</td>
      <td><div class="report-progress"><span style="width:${Math.max(0, Math.min(100, Number(subject.percentage)))}%"></span></div></td><td>${subject.passed ? "Pass" : "Below pass mark"}</td></tr>`).join("")}
      </tbody></table></div>
      <div class="report-summary"><div class="report-summary-item"><span>Total marks</span><strong>${Number(report.totalMarks).toFixed(2)} / ${Number(report.maxMarks).toFixed(0)}</strong></div>
      <div class="report-summary-item highlight"><span>Percentage</span><strong>${percent(report.percentage)}</strong></div><div class="report-summary-item highlight"><span>Grade</span><strong>${esc(report.grade)}</strong></div>
      <div class="report-summary-item"><span>Final result · Rank</span><strong>${esc(report.result)} · ${esc(report.rank)}</strong></div></div>
      <div class="report-remarks"><div class="report-remark"><span>Teacher’s remark</span><strong>${esc(report.teacherRemark || "No teacher remark has been added.")}</strong></div>
      <div class="report-remark"><span>Performance reflection</span><strong>${esc(report.autoRemark)}</strong></div></div>
      ${grades.length ? `<div class="report-legend">${grades.map((grade) => `<span class="grade-legend-chip">${esc(grade.gradeValue)} · ${Number(grade.minPercentage)}–${Number(grade.maxPercentage)}%</span>`).join("")}</div>` : ""}
      <div class="report-signatures"><div class="signature">Class teacher</div><div class="signature">Parent / guardian</div><div class="signature">Principal</div></div>
      <footer class="report-footer"><span>Verification code: ${esc(report.verificationCode)}</span><span>Generated ${esc(report.generatedAt || "")} · ${esc(schoolName)}</span></footer></article>`;
  }

  async function openReport(studentId, examId) {
    try {
      const [reports, grades] = await Promise.all([api(`/api/reports/${encodeURIComponent(studentId)}`), api("/api/grades")]);
      const report = reports.find((item) => item.examId === examId);
      if (!report) throw new Error("This report is not available in your account.");
      state.activeReport = report;
      $("#page-content").innerHTML = `${pageHeader("STUDENT REPORT", report.studentName, `${report.examName} · ${report.className}`, `<button class="button button-secondary button-small" data-page="reports">← Back to reports</button>
        ${state.user.role !== "Student" ? `<button class="button button-secondary button-small" data-action="edit-remark" data-id="${esc(report.reportId)}">✎ Add remark</button>` : ""}
        <button class="button button-primary button-small" data-action="print-report">▣ Print / Save as PDF</button>`)}
        <div class="report-actions"></div>${reportSheet(report, grades)}`;
      if (state.user.role === "Student") {
        $("#page-content .page-heading .heading-actions").innerHTML = `<button class="button button-secondary button-small" data-page="my-reports">← My report cards</button><button class="button button-primary button-small" data-action="print-report">▣ Print / Save as PDF</button>`;
      }
    } catch (reason) { toast(reason.message, "error"); }
  }

  async function renderMyReports() {
    const reports = await api("/api/reports");
    $("#page-content").innerHTML = `<div class="welcome-strip"><div><span class="eyebrow">YOUR PROGRESS</span><h1>Your report cards, ${esc(state.user.name.split(" ")[0])} <span aria-hidden="true">✦</span></h1><p>A record of your effort and the progress you’re making.</p></div><div class="date-chip">${esc(state.user.className || "")}</div></div>
      ${reports.length ? `<div class="student-report-list">${reports.sort((a, b) => b.examName.localeCompare(a.examName)).map((report) => `<article class="student-report-card"><span class="badge badge-published">Published</span><h3 style="margin-top:13px">${esc(report.examName)}</h3><p>${esc(report.className)} · ${esc(report.generatedAt || "")}</p>
      <div class="student-report-score"><strong>${percent(report.percentage)}</strong><span>Grade <b>${esc(report.grade)}</b><br>Rank ${esc(report.rank)}</span></div>
      <div style="display:flex;gap:8px;margin-top:15px"><button class="button button-primary button-small" data-action="open-report" data-id="${esc(report.studentId)}" data-exam="${esc(report.examId)}">View report ↗</button><span class="badge ${report.result === "Pass" ? "badge-pass" : "badge-fail"}">${esc(report.result)}</span></div></article>`).join("")}</div>` :
      `<section class="card">${emptyInline("Your report is being prepared", "Your teacher will publish your report card here when it is ready.")}</section>`}`;
  }

  async function renderSubjects() {
    const subjects = await api("/api/subjects");
    state.subjects = subjects;
    $("#page-content").innerHTML = `${pageHeader("ACADEMIC SETUP", "Subjects", "Configure the subjects that shape each student’s report.", `<button class="button button-primary button-small" data-action="add-subject">＋ Add subject</button>`)}
      <section class="card"><div class="table-wrap"><table><thead><tr><th>Subject</th><th>Subject ID</th><th>Maximum marks</th><th>Passing marks</th><th>Pass threshold</th></tr></thead><tbody>
      ${subjects.map((item, index) => `<tr><td><div class="student-cell"><span class="student-avatar" style="background:${["#f0eeff","#e7f7f4","#edf4ff","#fff6e8"][index % 4]};color:${gradeColors[index % gradeColors.length]}">${esc(item.subjectName.slice(0, 1))}</span><span class="table-primary">${esc(item.subjectName)}</span></div></td>
      <td>${esc(item.subjectId)}</td><td>${Number(item.maxMarks).toFixed(0)}</td><td>${Number(item.passingMarks).toFixed(0)}</td>
      <td><span class="badge badge-role">${(Number(item.passingMarks) / Number(item.maxMarks) * 100).toFixed(0)}%</span>
      <button class="link-button" data-action="edit-subject" data-id="${esc(item.subjectId)}">Edit</button><button class="link-button" data-action="delete-subject" data-id="${esc(item.subjectId)}">Remove</button></td></tr>`).join("")}</tbody></table></div></section>`;
  }

  async function renderTeachers() {
    const teachers = await api("/api/teachers");
    $("#page-content").innerHTML = `${pageHeader("PEOPLE & ROLES", "Teachers", "Your teaching team and their learning areas.", `<button class="button button-primary button-small" data-action="add-teacher">＋ Add teacher</button>`)}
      <section class="card"><div class="table-wrap"><table><thead><tr><th>Teacher</th><th>Teacher ID</th><th>Role</th><th>Subject</th><th>Class</th></tr></thead><tbody>
      ${teachers.map((teacher) => `<tr><td><div class="student-cell"><span class="student-avatar">${esc(initials(teacher.name))}</span><span class="table-primary">${esc(teacher.name)}</span></div></td>
      <td>${esc(teacher.teacherId)}</td><td><span class="badge badge-role">${esc(teacher.role)}</span></td><td>${esc(teacher.subject || "—")}</td><td>${esc(teacher.className || "—")}</td>
      <td><button class="link-button" data-action="edit-teacher" data-id="${esc(teacher.teacherId)}">Edit</button><button class="link-button" data-action="delete-teacher" data-id="${esc(teacher.teacherId)}">Remove</button></td></tr>`).join("")}</tbody></table></div></section>`;
  }

  async function renderActivity() {
    const events = await api("/api/audit");
    const rows = events.slice().reverse();
    $("#page-content").innerHTML = `${pageHeader("SCHOOL OVERSIGHT", "Activity log", "A transparent record of meaningful changes in your school.", `<span class="badge badge-role">${rows.length} events</span>`)}
      <section class="card"><div class="table-wrap"><table><thead><tr><th>Activity</th><th>Person</th><th>Details</th><th>When</th></tr></thead><tbody>
      ${rows.map((event) => `<tr><td><span class="activity-icon">◷</span> <span class="table-primary">${esc(event.action.replaceAll("_", " "))}</span></td><td>${esc(event.actor)}</td><td>${esc(event.detail)}</td><td>${esc(event.timestamp)}</td></tr>`).join("")}
      </tbody></table></div>${rows.length ? "" : emptyInline("A quiet start", "Actions taken in the school workspace will be recorded here.")}</section>`;
  }

  async function renderSettings() {
    const [grades, settings, classes, exams] = await Promise.all([
      api("/api/grades"), api("/api/settings"), api("/api/classes"), api("/api/exams")
    ]);
    $("#page-content").innerHTML = `${pageHeader("SCHOOL CONFIGURATION", "Settings", "Keep your school identity and grading rules in tune.")}
      <div class="settings-layout"><nav class="card settings-tabs" aria-label="Settings sections"><button class="settings-tab active">School profile</button><button class="settings-tab">Grade scale</button><button class="settings-tab">Classes &amp; exams</button></nav>
      <div class="settings-panels">
      <section class="card settings-panel"><div class="card-head"><div><h2 class="section-title">School profile</h2><p class="section-caption">The details shown across report cards.</p></div></div>
      <div class="card-body"><form id="school-settings-form" class="form-grid"><label class="control-label">School name<input class="input" name="schoolName" value="${esc(settings.schoolName)}" required></label>
      <label class="control-label">Academic year<input class="input" name="academicYear" value="${esc(settings.academicYear)}" required></label>
      <label class="control-label full">Passing rule<input class="input" value="${esc(settings.passingRule)}" disabled></label>
      <div class="full"><button class="button button-primary button-small" type="submit">Save school profile</button></div></form></div></section>
      <section class="card settings-panel" style="margin-top:14px"><div class="card-head"><div><h2 class="section-title">Grading scale</h2><p class="section-caption">Edit percentage bands. Each percentage maps to one grade.</p></div><button class="button button-primary button-small" data-action="save-grades">Save scale</button></div>
      <div class="card-body"><div class="grade-edit-row"><strong class="section-caption">GRADE</strong><strong class="section-caption">MINIMUM %</strong><strong class="section-caption">MAXIMUM %</strong></div>
      <div id="grade-editor">${grades.map((grade) => `<div class="grade-edit-row"><input class="input grade-value" value="${esc(grade.gradeValue)}" aria-label="Grade value">
      <input class="input grade-min" type="number" min="0" max="100" step="0.01" value="${Number(grade.minPercentage)}" aria-label="Minimum percentage">
      <input class="input grade-max" type="number" min="0" max="100" step="0.01" value="${Number(grade.maxPercentage)}" aria-label="Maximum percentage"></div>`).join("")}</div>
      <p class="section-caption">Ranges should be continuous and cover 0–100%. The default scale includes precise decimal boundaries.</p></div></section>
      <section class="card settings-panel" style="margin-top:14px"><div class="card-head"><div><h2 class="section-title">Classes &amp; examinations</h2><p class="section-caption">The active class groups and assessment weightage.</p></div><button class="button button-secondary button-small" data-action="add-class">＋ Class</button><button class="button button-secondary button-small" data-action="add-exam">＋ Exam</button></div>
      <div class="card-body"><div class="student-report-list">${classes.map((item) => `<div class="student-report-card"><span class="badge badge-role">CLASS</span><h3 style="margin-top:11px">${esc(item.className)}</h3>
      <button class="link-button" data-action="edit-class" data-id="${esc(item.className)}">Rename</button><button class="link-button" data-action="delete-class" data-id="${esc(item.className)}">Remove</button></div>`).join("")}</div>
      <div class="table-wrap" style="margin-top:15px"><table><thead><tr><th>Examination</th><th>Exam ID</th><th>Weightage</th><th></th></tr></thead><tbody>${exams.map((exam) => `<tr><td class="table-primary">${esc(exam.examName)}</td><td>${esc(exam.examId)}</td><td>${Number(exam.weightage)}%</td>
      <td><button class="link-button" data-action="edit-exam" data-id="${esc(exam.examId)}">Edit</button><button class="link-button" data-action="delete-exam" data-id="${esc(exam.examId)}">Remove</button></td></tr>`).join("")}</tbody></table></div></div></section></div></div>`;
    $("#school-settings-form").addEventListener("submit", saveSettings);
    $$(".settings-tab").forEach((tab) => tab.addEventListener("click", () => {
      $$(".settings-tab").forEach((item) => item.classList.remove("active"));
      tab.classList.add("active");
      const target = tab.textContent.includes("Grade") ? $(".settings-panels .settings-panel:nth-child(2)") :
        tab.textContent.includes("Classes") ? $(".settings-panels .settings-panel:nth-child(3)") : $(".settings-panels .settings-panel:first-child");
      target?.scrollIntoView({ behavior: "smooth", block: "start" });
    }));
  }

  async function saveSettings(event) {
    event.preventDefault();
    const form = new FormData(event.currentTarget);
    try {
      await api("/api/settings", { method: "PUT", body: {
        schoolName: form.get("schoolName"), academicYear: form.get("academicYear")
      } });
      toast("School profile updated.");
    } catch (reason) { toast(reason.message, "error"); }
  }

  async function saveGrades() {
    const rows = $$("#grade-editor .grade-edit-row");
    const grades = rows.map((row) => ({
      gradeValue: $(".grade-value", row).value.trim(),
      minPercentage: Number($(".grade-min", row).value),
      maxPercentage: Number($(".grade-max", row).value)
    }));
    try {
      await api("/api/grades", { method: "PUT", body: { grades } });
      toast("Grading scale updated.");
    } catch (reason) { toast(reason.message, "error"); }
  }

  async function renderImports() {
    $("#page-content").innerHTML = `${pageHeader("DATA TOOLS", "Import data", "Bring your student and assessment data in with a clear validation preview.")}
      <section class="card"><div class="card-head"><div><h2 class="section-title">CSV import</h2><p class="section-caption">Choose a template type, paste CSV, preview validation, then confirm.</p></div></div>
      <div class="card-body"><div class="form-grid"><label class="control-label">What would you like to import?<select id="import-type" class="select"><option value="students">Student directory</option><option value="marks">Assessment marks</option></select></label>
      <div></div><label class="control-label full">Paste CSV rows<textarea class="textarea" id="import-csv" spellcheck="false" placeholder="studentId,name,rollNumber,className,dateOfBirth&#10;STU-3001,Jordan Rivera,1,Grade 10-A,2010-03-15"></textarea></label>
      <div class="full" style="display:flex;gap:8px"><button class="button button-secondary button-small" data-action="csv-template">Load example template</button><button class="button button-primary button-small" data-action="preview-import">Validate &amp; preview</button></div></div>
      <div id="import-result"></div></div></section>`;
  }

  async function previewImport(commit = false) {
    const type = $("#import-type").value;
    const csv = $("#import-csv").value;
    try {
      const result = await api(`/api/import/${type}`, { method: "POST", body: { csv, commit } });
      const errors = result.errors || [];
      $("#import-result").innerHTML = `<div class="csv-preview"><div class="table-wrap"><table><thead><tr><th>Preview</th><th>Valid rows</th><th>Issues</th></tr></thead><tbody><tr><td>${(result.preview || []).length} row(s)</td><td><span class="badge badge-pass">${(result.preview || []).length - errors.length}</span></td><td>${errors.length ? `<span class="badge badge-fail">${errors.length} issue(s)</span>` : `<span class="badge badge-pass">No issues</span>`}</td></tr></tbody></table></div>
      ${(result.preview || []).length ? `<div class="table-wrap"><table><thead><tr>${Object.keys(result.preview[0]).map((key) => `<th>${esc(key)}</th>`).join("")}</tr></thead><tbody>${result.preview.slice(0, 10).map((item) => `<tr>${Object.values(item).map((value) => `<td>${esc(value)}</td>`).join("")}</tr>`).join("")}</tbody></table></div>` : ""}</div>
      ${errors.length ? `<div class="import-errors">${errors.map((error) => `Row ${esc(error.row)}: ${esc(error.error)}`).join("<br>")}</div>` : ""}
      ${!commit && result.valid && (result.preview || []).length ? `<div style="margin-top:13px"><button class="button button-primary button-small" data-action="commit-import">Import ${(result.preview || []).length} rows</button></div>` : ""}
      ${commit ? `<div class="import-errors" style="color:var(--teal);background:var(--teal-soft)">Imported ${result.imported} rows successfully.</div>` : ""}`;
      if (commit) toast(`${result.imported} rows imported.`);
    } catch (reason) { toast(reason.message, "error"); }
  }

  async function addStudentModal() {
    try { await loadReferenceData(); } catch { state.classes = []; }
    openModal("Add a student", "Give a new learner a place in your school community.", `
      <form id="student-form" class="form-grid"><label class="control-label">Student ID<input class="input" name="studentId" placeholder="STU-3001" required></label>
      <label class="control-label">Full name<input class="input" name="name" required></label><label class="control-label">Roll number<input class="input" name="rollNumber" required></label>
      <label class="control-label">Class / section<select class="select" name="className" required>${state.classes.map((item) => `<option value="${esc(item.className)}">${esc(item.className)}</option>`).join("")}</select></label>
      <label class="control-label full">Date of birth<input class="input" type="date" name="dateOfBirth" required></label>
      <div class="full"><p class="section-caption">Initial password: <strong>welcome123</strong> · Share it securely with the student.</p></div>
      </form>`, "Create student", async () => {
        const form = $("#student-form");
        if (!form.reportValidity()) return false;
        const values = Object.fromEntries(new FormData(form).entries());
        await api("/api/students", { method: "POST", body: values });
        toast("Student added. Their account is ready.");
        await navigate("students");
        return true;
      });
  }

  async function addSubjectModal(subject = null) {
    openModal(subject ? "Edit subject" : "Add a subject",
      subject ? `Update the assessment scale for ${subject.subjectName}.` : "Set the assessment scale used for this subject.", `
      <form id="subject-form" class="form-grid"><label class="control-label">Subject ID<input class="input" ${subject ? `value="${esc(subject.subjectId)}" disabled` : 'name="subjectId" placeholder="SUB-ART" required'}></label>
      <label class="control-label">Subject name<input class="input" name="subjectName" value="${esc(subject?.subjectName || "")}" required></label>
      <label class="control-label">Maximum marks<input class="input" name="maxMarks" type="number" min="1" value="${Number(subject?.maxMarks || 100)}" required></label>
      <label class="control-label">Passing marks<input class="input" name="passingMarks" type="number" min="0" value="${Number(subject?.passingMarks || 40)}" required></label></form>`, subject ? "Save changes" : "Add subject", async () => {
      const form = $("#subject-form"); if (!form.reportValidity()) return false;
      const fields = Object.fromEntries(new FormData(form).entries());
      const body = { ...fields, maxMarks: Number(fields.maxMarks), passingMarks: Number(fields.passingMarks) };
      if (subject) await api(`/api/subjects/${encodeURIComponent(subject.subjectId)}`, { method: "PUT", body });
      else await api("/api/subjects", { method: "POST", body });
      toast(subject ? "Subject updated." : "Subject added.");
      await navigate("subjects");
      return true;
    });
  }

  async function deleteSubject(id) {
    const subject = state.subjects.find((item) => item.subjectId === id);
    if (!subject) return toast("Subject was not found.", "error");
    confirmModal("Remove subject?", `Remove ${subject.subjectName} from the academic setup.`,
      "Subjects with marks or teacher assignments cannot be deleted.", async () => {
        await api(`/api/subjects/${encodeURIComponent(id)}`, { method: "DELETE" });
        toast("Subject removed.");
        await navigate("subjects");
        return true;
      });
  }

  async function addTeacherModal(teacher = null) {
    const [classes, subjects] = await Promise.all([api("/api/classes"), api("/api/subjects")]);
    openModal(teacher ? "Edit teacher" : "Add a teacher",
      teacher ? `Update the role and assignment for ${teacher.name}.` : "Assign a role that matches their responsibilities.", `
      <form id="teacher-form" class="form-grid"><label class="control-label">Teacher ID<input class="input" ${teacher ? `value="${esc(teacher.teacherId)}" disabled` : 'name="teacherId" placeholder="TCH-1009" required'}></label>
      <label class="control-label">Full name<input class="input" name="name" value="${esc(teacher?.name || "")}" required></label>
      <label class="control-label">Role<select class="select" name="role"><option ${teacher?.role === "Class Teacher" ? "selected" : ""}>Class Teacher</option><option ${teacher?.role === "Subject Teacher" ? "selected" : ""}>Subject Teacher</option></select></label>
      <label class="control-label">Subject<select class="select" name="subject"><option value="">No subject</option>${subjects.map((item) => `<option ${item.subjectName === teacher?.subject ? "selected" : ""}>${esc(item.subjectName)}</option>`).join("")}</select></label>
      <label class="control-label full">Assigned class<select class="select" name="className"><option value="">No class</option>${classes.map((item) => `<option ${item.className === teacher?.className ? "selected" : ""}>${esc(item.className)}</option>`).join("")}</select></label>
      ${teacher ? "" : `<div class="full"><p class="section-caption">Initial password: <strong>welcome123</strong> · Share it securely with the teacher.</p></div>`}</form>`, teacher ? "Save changes" : "Add teacher", async () => {
      const form = $("#teacher-form"); if (!form.reportValidity()) return false;
      const values = Object.fromEntries(new FormData(form).entries());
      if (teacher) await api(`/api/teachers/${encodeURIComponent(teacher.teacherId)}`, { method: "PUT", body: values });
      else await api("/api/teachers", { method: "POST", body: values });
      toast(teacher ? "Teacher profile updated." : "Teacher account created.");
      await navigate("teachers");
      return true;
    });
  }

  async function editTeacherModal(id) {
    const teachers = await api("/api/teachers");
    const teacher = teachers.find((item) => item.teacherId === id);
    if (!teacher) return toast("Teacher was not found.", "error");
    await addTeacherModal(teacher);
  }

  async function deleteTeacher(id) {
    const teachers = await api("/api/teachers");
    const teacher = teachers.find((item) => item.teacherId === id);
    if (!teacher) return toast("Teacher was not found.", "error");
    confirmModal("Remove teacher account?", `Remove ${teacher.name} and revoke their workspace access.`,
      "This removes the teacher's login account.", async () => {
        await api(`/api/teachers/${encodeURIComponent(id)}`, { method: "DELETE" });
        toast("Teacher account removed.");
        await navigate("teachers");
        return true;
      });
  }

  function openModal(title, description, body, confirmLabel, onConfirm, confirmClass = "button-primary") {
    const root = $("#modal-root");
    root.innerHTML = `<div class="modal-backdrop" role="presentation"><section class="modal" role="dialog" aria-modal="true" aria-labelledby="modal-title">
      <header class="modal-head"><div><h2 id="modal-title">${esc(title)}</h2><p>${esc(description)}</p></div><button class="icon-button" data-action="close-modal" aria-label="Close dialog">×</button></header>
      <div class="modal-body">${body}</div><footer class="modal-foot"><button class="button button-secondary button-small" data-action="close-modal">Cancel</button>
      <button class="button ${confirmClass} button-small" data-action="modal-confirm">${esc(confirmLabel)}</button></footer></section></div>`;
    root.dataset.onConfirm = "true";
    root._confirm = async () => {
      const button = $('[data-action="modal-confirm"]', root);
      button.disabled = true;
      try {
        const close = await onConfirm();
        if (close !== false) root.replaceChildren();
      } catch (reason) { toast(reason.message, "error"); }
      finally { button.disabled = false; }
    };
    $('[data-action="modal-confirm"]', root).focus();
  }

  function confirmModal(title, description, action, callback) {
    openModal(title, description, `<p class="section-caption">${esc(action)}</p>`, "Continue", callback, "button-danger");
  }

  function eventDelegation() {
    $("#main-nav").addEventListener("click", (event) => {
      const button = event.target.closest("[data-page]");
      if (button) navigate(button.dataset.page);
    });
    $("#page-content").addEventListener("click", async (event) => {
      const page = event.target.closest("[data-page]");
      if (page) { await navigate(page.dataset.page); return; }
      const button = event.target.closest("[data-action]");
      if (!button) return;
      const { action } = button.dataset;
      try {
        if (action === "add-student") await addStudentModal();
        else if (action === "edit-student") await editStudentModal(button.dataset.id);
        else if (action === "delete-student") deleteStudent(button.dataset.id);
        else if (action === "add-subject") await addSubjectModal();
        else if (action === "edit-subject") {
          const subject = state.subjects.find((item) => item.subjectId === button.dataset.id);
          if (subject) await addSubjectModal(subject);
        }
        else if (action === "delete-subject") deleteSubject(button.dataset.id);
        else if (action === "add-teacher") await addTeacherModal();
        else if (action === "edit-teacher") await editTeacherModal(button.dataset.id);
        else if (action === "delete-teacher") await deleteTeacher(button.dataset.id);
        else if (action === "save-marks") await saveMarks();
        else if (action === "marks-refresh") await renderMarks();
        else if (action === "generate-reports") await generateReports();
        else if (action === "open-report") await openReport(button.dataset.id, button.dataset.exam);
        else if (action === "print-report") window.print();
        else if (action === "student-reports") await openStudentProfile(button.dataset.id);
        else if (action === "student-page") { state.pageNumber = Number(button.dataset.pageNumber); renderStudentRows(); }
        else if (action === "export-results") await exportResults();
        else if (action === "toggle-publish") await togglePublish(button.dataset.published === "true");
        else if (action === "print-class") await printClass();
        else if (action === "edit-remark") await editRemark(button.dataset.id);
        else if (action === "save-grades") await saveGrades();
        else if (action === "preview-import") await previewImport(false);
        else if (action === "commit-import") await previewImport(true);
        else if (action === "csv-template") loadCsvTemplate();
        else if (action === "add-class") await addClassModal();
        else if (action === "edit-class") await editClassModal(button.dataset.id);
        else if (action === "delete-class") deleteClass(button.dataset.id);
        else if (action === "add-exam") await addExamModal();
        else if (action === "edit-exam") await editExamModal(button.dataset.id);
        else if (action === "delete-exam") deleteExam(button.dataset.id);
        else if (action === "retry") await navigate(state.page);
      } catch (reason) { toast(reason.message, "error"); }
    });
    $("#modal-root").addEventListener("click", (event) => {
      const action = event.target.closest("[data-action]")?.dataset.action;
      if (action === "close-modal") $("#modal-root").replaceChildren();
      if (action === "modal-confirm") $("#modal-root")._confirm?.();
    });
    $("#top-user").addEventListener("click", showUserMenu);
    $("#sidebar-user").addEventListener("click", (event) => {
      if (event.target.closest("[data-action='user-menu']")) showUserMenu();
    });
    $("#sidebar-collapse").addEventListener("click", () => {
      state.isCollapsed = !state.isCollapsed;
      $("#workspace").classList.toggle("sidebar-collapsed", state.isCollapsed);
      localStorage.setItem("northstar-sidebar", state.isCollapsed ? "collapsed" : "expanded");
    });
    $("#mobile-menu").addEventListener("click", () => $("#workspace").classList.toggle("mobile-nav-open"));
    $$(".theme-toggle").forEach((button) => button.addEventListener("click", () => {
      applyTheme(document.documentElement.dataset.theme === "dark" ? "light" : "dark");
    }));
    $("#global-search").addEventListener("keydown", (event) => {
      if (event.key === "Enter") {
        if (state.user.role === "Student") return;
        navigate("students").then(() => { $("#table-search").value = event.target.value; $("#table-search").dispatchEvent(new Event("input")); });
      }
    });
    $("#login-form").addEventListener("submit", (event) => {
      event.preventDefault();
      signIn($("#login-id").value.trim(), $("#login-password").value);
    });
    $(".password-toggle").addEventListener("click", (event) => {
      const input = $("#login-password");
      const visible = input.type === "password";
      input.type = visible ? "text" : "password";
      event.currentTarget.textContent = visible ? "Hide" : "Show";
      event.currentTarget.setAttribute("aria-label", visible ? "Hide password" : "Show password");
    });
    document.addEventListener("keydown", (event) => {
      if (event.key === "Escape") {
        $("#modal-root").replaceChildren();
        $(".menu-popover")?.remove();
        $("#workspace").classList.remove("mobile-nav-open");
      }
      if (event.key === "/" && !["INPUT", "TEXTAREA", "SELECT"].includes(document.activeElement.tagName)) {
        event.preventDefault();
        $("#global-search").focus();
      }
    });
    document.addEventListener("click", (event) => {
      if (!event.target.closest(".menu-popover") && !event.target.closest("#top-user") &&
          !event.target.closest("[data-action='user-menu']")) $(".menu-popover")?.remove();
    });
  }

  function showUserMenu() {
    $(".menu-popover")?.remove();
    const menu = document.createElement("div");
    menu.className = "menu-popover";
    menu.innerHTML = `<button data-action="menu-theme">◐ Appearance</button><button data-action="menu-sign-out">↪ Sign out</button>`;
    document.body.append(menu);
    menu.addEventListener("click", (event) => {
      const action = event.target.closest("button")?.dataset.action;
      if (action === "menu-sign-out") signOut();
      if (action === "menu-theme") applyTheme(document.documentElement.dataset.theme === "dark" ? "light" : "dark");
      menu.remove();
    });
  }

  async function generateReports() {
    await loadReferenceData();
    const className = state.user.role === "Class Teacher" ? state.user.className : "";
    if (!className) {
      openModal("Generate report cards", "Select the class and assessment to calculate student results.", `
        <form id="generate-form" class="form-grid"><label class="control-label">Class<select class="select" name="className" required>${state.classes.map((item) => `<option>${esc(item.className)}</option>`).join("")}</select></label>
        <label class="control-label">Assessment<select class="select" name="examId"><option value="overall">Weighted overall</option>${state.exams.map((exam) => `<option value="${esc(exam.examId)}">${esc(exam.examName)}</option>`).join("")}</select></label></form>`, "Generate", async () => {
        const form = $("#generate-form"); if (!form.reportValidity()) return false;
        const values = Object.fromEntries(new FormData(form).entries());
        const result = await api("/api/reports/generate", { method: "POST", body: values });
        state.activeExam = values.examId; toast(`${result.length} report cards calculated.`); await navigate("reports"); return true;
      });
    } else {
      openModal("Generate report cards", `Calculate results for ${className}.`, `
        <form id="generate-form" class="form-grid"><label class="control-label full">Assessment<select class="select" name="examId"><option value="overall">Weighted overall</option>${state.exams.map((exam) => `<option value="${esc(exam.examId)}">${esc(exam.examName)}</option>`).join("")}</select></label></form>`, "Generate", async () => {
        const examId = new FormData($("#generate-form")).get("examId");
        const result = await api("/api/reports/generate", { method: "POST", body: { className, examId } });
        state.activeExam = examId; toast(`${result.length} report cards calculated.`); await navigate("reports"); return true;
      });
    }
  }

  async function togglePublish(published) {
    const className = $("#report-class")?.value || (state.user.role === "Class Teacher" ? state.user.className : "");
    const examId = state.activeExam;
    const examName = examId === "overall" ? "Weighted Overall" :
      state.exams.find((exam) => exam.examId === examId)?.examName || examId;
    const targetStudents = state.students.filter((student) => !className || student.className === className);
    const eligibleCount = targetStudents.filter((student) => hasMarksForAssessment(student.studentId, examId)).length;
    const skippedCount = targetStudents.length - eligibleCount;
    const targetName = className || "all classes";
    const action = published ? "Publish" : "Unpublish";
    const skippedNote = skippedCount
      ? ` ${skippedCount} student(s) will be skipped: marks not entered.`
      : "";
    confirmModal(`${action} ${examName} results?`,
      `This changes only ${examName} report cards for ${targetName}.`,
      `${action} ${examName} results for ${targetName} (${eligibleCount} students)?${skippedNote}`,
      async () => {
        const body = { published, examId };
        if (className) body.className = className;
        else body.studentIds = targetStudents.map((student) => student.studentId);
        const result = await api("/api/reports/publish", { method: "POST", body });
        if (result.warning) toast(`${result.updated} report cards ${published ? "published" : "unpublished"}. ${result.warning}`, "error");
        else toast(`${result.updated} ${examName} report card(s) ${published ? "published" : "unpublished"}.`);
        await renderReports();
        return true;
      });
  }

  async function editRemark(reportId) {
    const report = state.activeReport;
    openModal("Add a teacher remark", "A short, encouraging note becomes part of the student’s report.", `
      <form id="remark-form"><label class="control-label">Teacher’s remark<textarea class="textarea" name="teacherRemark" maxlength="500" required>${esc(report?.teacherRemark || "")}</textarea></label></form>`, "Save remark", async () => {
      const form = $("#remark-form"); if (!form.reportValidity()) return false;
      const value = new FormData(form).get("teacherRemark");
      const updated = await api("/api/reports/remark", { method: "PUT", body: { reportId, teacherRemark: value } });
      state.activeReport = updated;
      toast("Teacher remark saved.");
      const grades = await api("/api/grades");
      $("#page-content").innerHTML = `${pageHeader("STUDENT REPORT", updated.studentName, `${updated.examName} · ${updated.className}`, `<button class="button button-secondary button-small" data-page="reports">← Back to reports</button><button class="button button-secondary button-small" data-action="edit-remark" data-id="${esc(updated.reportId)}">✎ Add remark</button><button class="button button-primary button-small" data-action="print-report">▣ Print / Save as PDF</button>`)}${reportSheet(updated, grades)}`;
      return true;
    });
  }

  async function exportResults() {
    const className = $("#report-class")?.value || (state.user.role === "Class Teacher" ? state.user.className : "");
    const params = new URLSearchParams({ examId: state.activeExam });
    if (className) params.set("className", className);
    const response = await fetch(`/api/export/results.csv?${params}`, { headers: { Authorization: `Bearer ${state.token}` } });
    if (!response.ok) {
      let error = "Unable to export results.";
      try { error = (await response.json()).error || error; } catch { /* Keep the clear default error. */ }
      toast(error, "error"); return;
    }
    const blob = await response.blob();
    const link = document.createElement("a");
    link.href = URL.createObjectURL(blob);
    link.download = "class-results.csv";
    link.click();
    URL.revokeObjectURL(link.href);
    toast("Results exported as CSV.");
  }

  async function printClass() {
    const className = $("#report-class")?.value || (state.user.role === "Class Teacher" ? state.user.className : "");
    if (!className && state.user.role === "Admin") {
      toast("Choose one class before printing a whole class.", "error");
      $("#report-class")?.focus();
      return;
    }
    const reports = await api("/api/reports");
    const classReports = reports.filter((report) => report.className === className && report.examId === state.activeExam);
    if (!classReports.length) { toast("Generate reports before printing this class.", "error"); return; }
    const grades = await api("/api/grades");
    $("#page-content").innerHTML = classReports.map((report) => reportSheet(report, grades)).join("");
    window.print();
    window.setTimeout(() => navigate("reports"), 900);
  }

  async function openStudentProfile(studentId) {
    try {
      const [students, reports, exams] = await Promise.all([api("/api/students"), api(`/api/reports/${encodeURIComponent(studentId)}`), api("/api/exams")]);
      const student = students.find((item) => item.studentId === studentId);
      if (!student) throw new Error("Student was not found.");
      const applicable = reports.filter((report) => state.user.role !== "Student" || report.published);
      const latest = applicable[0];
      const strengths = (latest?.subjects || []).slice().sort((a, b) => b.percentage - a.percentage);
      const strongest = strengths[0];
      const focus = strengths[strengths.length - 1];
      const recentReportsHtml = applicable.length
        ? `<div class="rank-list">${applicable.map((report) => `<div class="rank-row"><span class="rank-number">✦</span><span class="rank-copy"><strong>${esc(report.examName)}</strong><span>${esc(report.result)} · Grade ${esc(report.grade)}</span></span><strong class="rank-score">${percent(report.percentage)}</strong><button class="link-button" data-action="open-report" data-id="${esc(studentId)}" data-exam="${esc(report.examId)}">View ↗</button></div>`).join("")}</div>`
        : emptyInline("No published report yet", "A report will appear here after it is generated and published.");
      const strengthHtml = strongest
        ? `<div class="rank-row"><span class="rank-number">✦</span><span class="rank-copy"><strong>Strength · ${esc(strongest.subjectName)}</strong><span>A confident area to keep building on</span></span><strong class="rank-score">${percent(strongest.percentage)}</strong></div>
          <div class="rank-row"><span class="rank-number">↗</span><span class="rank-copy"><strong>Next step · ${esc(focus.subjectName)}</strong><span>A chance to grow with focused practice</span></span><strong class="rank-score">${percent(focus.percentage)}</strong></div>`
        : emptyInline("Subject insights are on their way", "They’ll appear once a report card is available.");
      const progressHtml = lineChart(exams.map((exam) => ({
        label: exam.examName,
        value: applicable.find((report) => report.examId === exam.examId)?.percentage || 0
      })));
      $("#page-content").innerHTML = `${pageHeader("STUDENT PROFILE", "Progress at a glance", "A student profile built around effort, growth, and possibility.", `<button class="button button-secondary button-small" data-page="students">← Back to students</button>`)}
        <section class="card profile-hero"><span class="profile-avatar">${esc(initials(student.name))}</span><div class="profile-name"><h2>${esc(student.name)}</h2><p>${esc(student.studentId)} · ${esc(student.className)} · Roll ${esc(student.rollNumber)}</p></div>
        <div class="profile-mini-stats"><div class="profile-mini-stat"><span>Latest grade</span><strong>${esc(latest?.grade || "—")}</strong></div><div class="profile-mini-stat"><span>Average</span><strong>${latest ? percent(latest.percentage) : "—"}</strong></div>
        <div class="profile-mini-stat"><span>Attendance</span><strong>${latest ? percent(latest.attendancePercentage) : "—"}</strong></div></div></section>
        <div class="dashboard-grid equal"><section class="card"><div class="card-head"><div><h2 class="section-title">Exam-by-exam progress</h2><p class="section-caption">A student’s academic journey across assessments.</p></div></div>
        <div class="card-body chart-area">${progressHtml}</div></section>
        <section class="card"><div class="card-head"><div><h2 class="section-title">Strengths &amp; next steps</h2><p class="section-caption">A subject-level look at the latest report.</p></div></div>
        <div class="card-body">${strengthHtml}</div></section>
        <section class="card"><div class="card-head"><div><h2 class="section-title">Recent report cards</h2><p class="section-caption">Published milestones and progress.</p></div></div><div class="card-body">${recentReportsHtml}</div></section></div>`;
    } catch (reason) { toast(reason.message, "error"); }
  }

  function loadCsvTemplate() {
    const marks = $("#import-type").value === "marks";
    $("#import-csv").value = marks
      ? "studentId,subjectId,examId,marksObtained\nSTU-2001,SUB-MATH,EX-UNIT,84"
      : "studentId,name,rollNumber,className,dateOfBirth\nSTU-3001,Jordan Rivera,1,Grade 10-A,2010-03-15";
  }

  async function addClassModal() {
    openModal("Add a class", "Create a class or section for the learning community.", `
      <form id="class-form"><label class="control-label">Class name<input class="input" name="className" placeholder="Grade 9-A" required></label></form>`, "Create class", async () => {
      const form = $("#class-form"); if (!form.reportValidity()) return false;
      await api("/api/classes", { method: "POST", body: Object.fromEntries(new FormData(form).entries()) });
      toast("Class created."); await renderSettings(); return true;
    });
  }

  async function editClassModal(className) {
    openModal("Rename class", `Rename ${className} across students and reports.`, `
      <form id="class-form"><label class="control-label">New class name<input class="input" name="newClassName" value="${esc(className)}" required></label></form>`, "Save class", async () => {
      const form = $("#class-form");
      if (!form.reportValidity()) return false;
      await api("/api/classes", { method: "PUT", body: { className, newClassName: new FormData(form).get("newClassName") } });
      toast("Class name updated.");
      await renderSettings();
      return true;
    });
  }

  function deleteClass(className) {
    confirmModal("Remove class?", `Remove ${className} from the school setup.`,
      "Classes with students must be emptied before they can be removed.", async () => {
        await api("/api/classes", { method: "DELETE", body: { className } });
        toast("Class removed.");
        await renderSettings();
        return true;
      });
  }

  async function addExamModal(exam = null) {
    openModal(exam ? "Edit examination" : "Add an examination",
      exam ? `Update assessment details for ${exam.examName}.` : "Set the weight used when calculating a weighted overall result.", `
      <form id="exam-form" class="form-grid"><label class="control-label">Exam ID<input class="input" ${exam ? `value="${esc(exam.examId)}" disabled` : 'name="examId" placeholder="EX-PROJECT" required'}></label>
      <label class="control-label">Exam name<input class="input" name="examName" value="${esc(exam?.examName || "")}" placeholder="Project assessment" required></label>
      <label class="control-label full">Weightage (%)<input class="input" name="weightage" type="number" min="1" max="100" value="${Number(exam?.weightage || 10)}" required></label></form>`, exam ? "Save changes" : "Add exam", async () => {
      const form = $("#exam-form"); if (!form.reportValidity()) return false;
      const fields = Object.fromEntries(new FormData(form).entries());
      const body = { ...fields, weightage: Number(fields.weightage) };
      if (exam) await api(`/api/exams/${encodeURIComponent(exam.examId)}`, { method: "PUT", body });
      else await api("/api/exams", { method: "POST", body });
      toast(exam ? "Examination updated." : "Examination added.");
      await renderSettings();
      return true;
    });
  }

  async function editExamModal(id) {
    await loadReferenceData();
    const exam = state.exams.find((item) => item.examId === id);
    if (exam) await addExamModal(exam);
  }

  function deleteExam(id) {
    const exam = state.exams.find((item) => item.examId === id);
    if (!exam) return toast("Examination was not found.", "error");
    confirmModal("Remove examination?", `Remove ${exam.examName} and its associated marks and reports.`,
      "This assessment data will be permanently removed.", async () => {
        await api(`/api/exams/${encodeURIComponent(id)}`, { method: "DELETE" });
        toast("Examination removed.");
        await renderSettings();
        return true;
      });
  }

  async function boot() {
    applyTheme(localStorage.getItem("northstar-theme") || "light");
    renderDemoCredentials();
    eventDelegation();
    if (!state.token) return showLogin();
    try {
      const user = await api("/api/me");
      state.user = { id: user.id, name: user.name, role: user.role, className: user.className, subject: user.subject };
      state.page = state.user.role === "Student" ? "my-reports" :
        state.user.role === "Subject Teacher" ? "marks" : "dashboard";
      renderShell();
      await navigate(state.page);
    } catch {
      state.token = "";
      sessionStorage.removeItem("northstar-token");
      showLogin();
    }
  }

  boot();
})();
