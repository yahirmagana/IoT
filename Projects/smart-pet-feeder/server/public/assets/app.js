const $ = (id) => document.getElementById(id);
const SVG_NS = "http://www.w3.org/2000/svg";
const DAY_MS = 24 * 60 * 60 * 1000;
let allEvents = [];

function formatNumber(value, places) {
  return Number(value || 0).toFixed(places);
}

function localDayStart(date) {
  const result = new Date(date);
  result.setHours(0, 0, 0, 0);
  return result;
}

function createSvgElement(name, attributes) {
  const element = document.createElementNS(SVG_NS, name);
  Object.entries(attributes || {}).forEach(([key, value]) => element.setAttribute(key, value));
  return element;
}

function addSvgText(svg, x, y, text, anchor) {
  const element = createSvgElement("text", { x, y, "text-anchor": anchor || "start" });
  element.textContent = text;
  svg.appendChild(element);
}

function renderBarChart(svgId, records, key, color, unit, days) {
  const svg = $(svgId);
  svg.replaceChildren();
  svg.setAttribute("viewBox", "0 0 900 280");
  svg.setAttribute("preserveAspectRatio", "none");

  const now = Date.now();
  const start = now - days * DAY_MS;
  const visible = records.filter((row) => {
    const time = Date.parse(row.timestamp);
    return row.code === 1 && Number.isFinite(time) && time >= start && time <= now;
  });

  const left = 54;
  const right = 14;
  const top = 14;
  const bottom = 47;
  const plotW = 900 - left - right;
  const plotH = 280 - top - bottom;
  const maxValue = Math.max(1, ...visible.map((row) => Number(row[key]) || 0));
  const scaleMax = Math.ceil(maxValue * 1.15);

  for (let tick = 0; tick <= 4; tick += 1) {
    const fraction = tick / 4;
    const y = top + plotH - fraction * plotH;
    const line = createSvgElement("line", {
      x1: left,
      y1: y,
      x2: left + plotW,
      y2: y,
      class: tick === 0 ? "axis-line" : "grid-line"
    });
    svg.appendChild(line);
    addSvgText(svg, left - 8, y + 3, formatNumber(scaleMax * fraction, 0), "end");
  }

  for (let tick = 0; tick <= 4; tick += 1) {
    const fraction = tick / 4;
    const time = new Date(start + fraction * (now - start));
    const label = time.toLocaleString(undefined, {
      month: "numeric",
      day: "numeric",
      hour: "numeric"
    });
    const x = left + fraction * plotW;
    addSvgText(svg, x, 263, label, tick === 0 ? "start" : (tick === 4 ? "end" : "middle"));
  }

  if (visible.length === 0) {
    const message = createSvgElement("text", {
      x: left + plotW / 2,
      y: top + plotH / 2,
      "text-anchor": "middle",
      class: "empty-chart"
    });
    message.textContent = "No feeding events in this period";
    svg.appendChild(message);
    return;
  }

  const width = Math.min(24, Math.max(5, plotW / (visible.length * 2.2)));
  visible.forEach((row) => {
    const time = Date.parse(row.timestamp);
    const x = left + ((time - start) / (now - start)) * plotW;
    const value = Math.max(0, Number(row[key]) || 0);
    const height = (value / scaleMax) * plotH;
    const rect = createSvgElement("rect", {
      x: Math.max(left, Math.min(left + plotW - width, x - width / 2)),
      y: top + plotH - height,
      width,
      height: Math.max(1, height),
      fill: color,
      class: "bar"
    });
    const title = createSvgElement("title");
    title.textContent = formatNumber(value, 1) + " " + unit + " at " +
      new Date(time).toLocaleString();
    rect.appendChild(title);
    svg.appendChild(rect);
  });
}

function speed(events) {
  const grams = events.reduce((sum, event) => sum + Number(event.ATE_g || 0), 0);
  const seconds = events.reduce((sum, event) => sum + Number(event.duration_s || 0), 0);
  return seconds > 0 ? grams / seconds : 0;
}

function updateStatistics() {
  const feeding = allEvents.filter((event) => event.code === 1);
  const now = new Date();
  const todayStart = localDayStart(now);
  const tomorrow = new Date(todayStart);
  tomorrow.setDate(tomorrow.getDate() + 1);
  const weekStart = new Date(todayStart);
  weekStart.setDate(weekStart.getDate() - 6);

  const today = feeding.filter((event) => {
    const date = new Date(event.timestamp);
    return date >= todayStart && date < tomorrow;
  });
  const lastSeven = feeding.filter((event) => new Date(event.timestamp) >= weekStart);
  const todayGrams = today.reduce((sum, event) => sum + event.ATE_g, 0);
  const sevenDayGrams = lastSeven.reduce((sum, event) => sum + event.ATE_g, 0);

  $("todayGrams").textContent = formatNumber(todayGrams, 1);
  $("todaySpeed").textContent = formatNumber(speed(today), 2);
  $("dailyAverage").textContent = formatNumber(sevenDayGrams / 7, 1);

  const selectedDays = Number($("rangeSelect").value) || 7;
  const selectedStart = Date.now() - selectedDays * DAY_MS;
  const selected = feeding.filter((event) => Date.parse(event.timestamp) >= selectedStart);
  $("periodSpeed").textContent = formatNumber(speed(selected), 2);
  $("periodSpeedCaption").textContent = "Last " + selectedDays +
    " days: total food divided by total feeding time";

  renderBarChart("foodChart", allEvents, "ATE_g", "#45a582", "g", selectedDays);
  renderBarChart("durationChart", allEvents, "duration_s", "#e0a65e", "sec", selectedDays);
}

function addEventRow(tbody, event) {
  const row = document.createElement("tr");
  const timeCell = document.createElement("td");
  timeCell.textContent = new Date(event.timestamp).toLocaleString();

  const kindCell = document.createElement("td");
  const badge = document.createElement("span");
  badge.className = "event-badge" + (event.code === -1 ? " refill" : "");
  badge.textContent = event.code === -1 ? "REFILL" : "ATE";
  kindCell.appendChild(badge);

  const amountCell = document.createElement("td");
  amountCell.textContent = formatNumber(event.ATE_g, 1) + " g";
  const durationCell = document.createElement("td");
  durationCell.textContent = event.code === -1 ? "—" : event.duration_s + " s";

  row.append(timeCell, kindCell, amountCell, durationCell);
  tbody.appendChild(row);
}

function updateEventTable() {
  const tbody = $("eventRows");
  tbody.replaceChildren();
  const latest = [...allEvents].sort((a, b) =>
    Date.parse(b.timestamp) - Date.parse(a.timestamp)
  ).slice(0, 12);

  if (latest.length === 0) {
    const row = document.createElement("tr");
    const cell = document.createElement("td");
    cell.colSpan = 4;
    cell.className = "empty-cell";
    cell.textContent = "No events recorded yet.";
    row.appendChild(cell);
    tbody.appendChild(row);
    return;
  }

  latest.forEach((event) => addEventRow(tbody, event));
}

async function loadDashboard() {
  $("connectionStatus").textContent = "Updating…";
  try {
    const response = await fetch("api/events.php?days=30", { cache: "no-store" });
    const payload = await response.json();
    if (!response.ok || !Array.isArray(payload.events)) {
      throw new Error(payload.error || "Could not load events.");
    }
    allEvents = payload.events;
    updateStatistics();
    updateEventTable();
    $("lastUpdated").textContent = "Updated " + new Date().toLocaleTimeString();
    $("connectionStatus").textContent = "Live data";
  } catch (error) {
    $("connectionStatus").textContent = "Data unavailable";
    const row = document.createElement("tr");
    const cell = document.createElement("td");
    cell.colSpan = 4;
    cell.className = "empty-cell";
    cell.textContent = "Could not load events. Check the server setup.";
    row.appendChild(cell);
    $("eventRows").replaceChildren(row);
  }
}

async function requestAnalysis() {
  const button = $("analyzeButton");
  const result = $("analysisResult");
  button.disabled = true;
  button.textContent = "Analyzing…";
  result.className = "analysis-result";
  result.textContent = "Reviewing recent feeding events…";

  try {
    const response = await fetch("api/analyze.php", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: "{}"
    });
    const payload = await response.json();
    if (!response.ok || !payload.analysis) {
      throw new Error(payload.error || "AI analysis is currently unavailable. Please try again.");
    }
    result.textContent = payload.analysis;
    if (/Status:\s*UNUSUAL/i.test(payload.analysis)) {
      result.classList.add("status-unusual");
    } else if (/Status:\s*NORMAL/i.test(payload.analysis)) {
      result.classList.add("status-normal");
    }
  } catch (error) {
    result.textContent = "AI analysis is currently unavailable. Please try again.";
  } finally {
    button.disabled = false;
    button.textContent = "Analyze feeding pattern";
  }
}

$("rangeSelect").addEventListener("change", updateStatistics);
$("refreshButton").addEventListener("click", loadDashboard);
$("analyzeButton").addEventListener("click", requestAnalysis);

loadDashboard();
window.setInterval(loadDashboard, 30000);

