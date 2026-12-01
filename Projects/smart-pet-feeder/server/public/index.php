<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="theme-color" content="#10231f">
  <title>Pet Feeding Monitor</title>
  <link rel="stylesheet" href="assets/app.css">
  <script src="assets/app.js" defer></script>
</head>
<body>
  <header class="topbar">
    <div class="brand-mark" aria-hidden="true">🐾</div>
    <div>
      <p class="eyebrow">SMART PET HEALTH</p>
      <h1>Feeding Monitor</h1>
    </div>
    <div class="topbar-status">
      <span class="live-dot"></span>
      <span id="connectionStatus">Loading data…</span>
    </div>
  </header>

  <main class="page">
    <section class="intro">
      <div>
        <p class="eyebrow">BOWL ACTIVITY</p>
        <h2>A clearer view of daily feeding</h2>
        <p class="muted">Weight changes are recorded only during a detected feeding session or when REFILL is pressed.</p>
      </div>
      <div class="controls">
        <label for="rangeSelect">Chart period</label>
        <select id="rangeSelect">
          <option value="7">Last 7 days</option>
          <option value="30">Last 30 days</option>
        </select>
        <button id="refreshButton" class="button button-secondary" type="button">Refresh</button>
      </div>
    </section>

    <section class="stats-grid" aria-label="Feeding statistics">
      <article class="stat-card">
        <p class="stat-label">Consumed today</p>
        <p class="stat-value"><span id="todayGrams">—</span><span class="unit">g</span></p>
        <p class="stat-caption">Total food from ATE events</p>
      </article>
      <article class="stat-card">
        <p class="stat-label">Eating speed today</p>
        <p class="stat-value"><span id="todaySpeed">—</span><span class="unit">g/s</span></p>
        <p class="stat-caption">Today’s grams divided by seconds</p>
      </article>
      <article class="stat-card">
        <p class="stat-label">Daily average</p>
        <p class="stat-value"><span id="dailyAverage">—</span><span class="unit">g/day</span></p>
        <p class="stat-caption">Last 7 calendar days, including zero days</p>
      </article>
      <article class="stat-card">
        <p class="stat-label">Selected-period speed</p>
        <p class="stat-value"><span id="periodSpeed">—</span><span class="unit">g/s</span></p>
        <p class="stat-caption" id="periodSpeedCaption">Food divided by total feeding time</p>
      </article>
    </section>

    <section class="chart-grid" aria-label="Feeding charts">
      <article class="panel chart-panel">
        <div class="panel-heading">
          <div>
            <p class="eyebrow">FOOD</p>
            <h3>Food consumed over time</h3>
          </div>
          <span class="chart-unit">grams</span>
        </div>
        <svg id="foodChart" class="chart" role="img" aria-label="Food consumed by feeding event"></svg>
      </article>
      <article class="panel chart-panel">
        <div class="panel-heading">
          <div>
            <p class="eyebrow">DURATION</p>
            <h3>Feeding duration over time</h3>
          </div>
          <span class="chart-unit">seconds</span>
        </div>
        <svg id="durationChart" class="chart" role="img" aria-label="Feeding duration by event"></svg>
      </article>
    </section>

    <section class="lower-grid">
      <article class="panel events-panel">
        <div class="panel-heading">
          <div>
            <p class="eyebrow">RECENT LOG</p>
            <h3>Latest events</h3>
          </div>
          <span id="lastUpdated" class="muted small"></span>
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr><th>Time</th><th>Event</th><th>Amount</th><th>Duration</th></tr>
            </thead>
            <tbody id="eventRows">
              <tr><td colspan="4" class="empty-cell">Loading events…</td></tr>
            </tbody>
          </table>
        </div>
      </article>

      <article class="panel analysis-panel">
        <div class="panel-heading">
          <div>
            <p class="eyebrow">GEMINI SUMMARY</p>
            <h3>Recent behavior</h3>
          </div>
          <span class="ai-chip">AI</span>
        </div>
        <p class="muted analysis-help">Compare the latest feeding with up to 19 earlier feeding events.</p>
        <button id="analyzeButton" class="button button-primary" type="button">Analyze feeding pattern</button>
        <div id="analysisResult" class="analysis-result" aria-live="polite">
          Press Analyze to request a short summary.
        </div>
      </article>
    </section>

    <footer class="footer">
      <span>Data refreshes automatically every 30 seconds.</span>
      <span>Gemini output is a behavior summary, not a veterinary diagnosis.</span>
    </footer>
  </main>
</body>
</html>

