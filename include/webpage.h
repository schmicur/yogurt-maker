/*
 * ESP32 Yogurt Maker Web Interface
 * Version 3.0 - With Power Recovery & Full Logging
 */

#ifndef WEBPAGE_H
#define WEBPAGE_H

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Yogurt Maker</title>
  <script src="https://cdn.jsdelivr.net/npm/chart.js"></script>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
      background: #1a1a2e;
      color: #eee;
      min-height: 100vh;
      padding: 16px;
    }
    .container { max-width: 500px; margin: 0 auto; }
    h1 {
      text-align: center;
      font-size: 1.5rem;
      margin-bottom: 20px;
      color: #fff;
    }

    /* Recovery Banner */
    .recovery-banner {
      background: linear-gradient(135deg, #f39c12, #e74c3c);
      border-radius: 12px;
      padding: 16px;
      margin-bottom: 16px;
      text-align: center;
      animation: pulse 2s infinite;
    }
    @keyframes pulse {
      0%, 100% { opacity: 1; }
      50% { opacity: 0.85; }
    }
    .recovery-banner h2 {
      font-size: 1.1rem;
      margin-bottom: 8px;
    }
    .recovery-banner p {
      font-size: 0.9rem;
      margin-bottom: 12px;
      opacity: 0.9;
    }
    .recovery-buttons {
      display: flex;
      gap: 10px;
      justify-content: center;
    }
    .recovery-buttons button {
      padding: 10px 20px;
      border-radius: 8px;
      border: none;
      font-weight: 600;
      cursor: pointer;
      font-size: 0.95rem;
    }
    .btn-resume {
      background: #fff;
      color: #e74c3c;
    }
    .btn-clear {
      background: rgba(255,255,255,0.2);
      color: #fff;
    }

    /* Tabs */
    .tabs {
      display: flex;
      background: #16213e;
      border-radius: 12px;
      padding: 4px;
      margin-bottom: 16px;
    }
    .tab {
      flex: 1;
      padding: 10px;
      text-align: center;
      border: none;
      background: none;
      color: #888;
      font-size: 0.9rem;
      cursor: pointer;
      border-radius: 8px;
      transition: all 0.2s;
    }
    .tab.active {
      background: #0f3460;
      color: #fff;
    }
    .tab-content { display: none; }
    .tab-content.active { display: block; }

    /* Cards */
    .card {
      background: #16213e;
      border-radius: 16px;
      padding: 20px;
      margin-bottom: 16px;
    }

    /* Temperature Display */
    .temp-display {
      text-align: center;
      padding: 24px 0;
    }
    .temp-value {
      font-size: 4rem;
      font-weight: 200;
      color: #fff;
    }
    .temp-unit { font-size: 1.5rem; color: #888; }
    .target-temp {
      font-size: 1rem;
      color: #888;
      margin-top: 8px;
    }
    .target-temp span { color: #f39c12; font-weight: 600; }

    /* Stage Info */
    .stage-info { text-align: center; }
    .stage-name {
      font-size: 1.3rem;
      font-weight: 600;
      margin-bottom: 8px;
    }
    .stage-progress {
      font-size: 0.85rem;
      color: #888;
      margin-bottom: 12px;
    }
    .time-remaining {
      font-size: 2rem;
      font-weight: 300;
      color: #4ecdc4;
    }

    /* Heater Status */
    .heater-status {
      display: flex;
      align-items: center;
      justify-content: center;
      gap: 8px;
      margin-top: 16px;
    }
    .heater-indicator {
      width: 12px;
      height: 12px;
      border-radius: 50%;
      background: #333;
    }
    .heater-indicator.on {
      background: #e74c3c;
      box-shadow: 0 0 10px #e74c3c;
    }

    /* Controls */
    .controls {
      display: grid;
      grid-template-columns: repeat(2, 1fr);
      gap: 10px;
    }
    .btn {
      padding: 14px;
      border: none;
      border-radius: 12px;
      font-size: 1rem;
      font-weight: 600;
      cursor: pointer;
      transition: transform 0.1s, opacity 0.2s;
    }
    .btn:active { transform: scale(0.96); }
    .btn:disabled { opacity: 0.4; cursor: not-allowed; }
    .btn-start { background: #27ae60; color: #fff; }
    .btn-stop { background: #e74c3c; color: #fff; }
    .btn-prev, .btn-skip { background: #3498db; color: #fff; }
    .btn-secondary { background: #34495e; color: #fff; }

    /* Chart Container */
    .chart-container {
      position: relative;
      height: 300px;
      margin: 16px 0;
    }

    /* Stats */
    .stats {
      display: grid;
      grid-template-columns: repeat(4, 1fr);
      gap: 8px;
      margin-bottom: 16px;
    }
    .stat {
      background: #0f3460;
      padding: 12px 8px;
      border-radius: 8px;
      text-align: center;
    }
    .stat-value {
      font-size: 1.1rem;
      font-weight: 600;
      color: #4ecdc4;
    }
    .stat-label {
      font-size: 0.7rem;
      color: #888;
      margin-top: 4px;
    }

    /* Log Info */
    .log-info {
      background: #0f3460;
      padding: 12px;
      border-radius: 8px;
      margin-bottom: 16px;
      font-size: 0.85rem;
    }
    .log-info .row {
      display: flex;
      justify-content: space-between;
      padding: 4px 0;
    }
    .log-info .label { color: #888; }
    .log-info .value { color: #4ecdc4; }

    /* Log Actions */
    .log-actions {
      display: flex;
      gap: 10px;
    }
    .log-actions button {
      flex: 1;
      padding: 12px;
      border: none;
      border-radius: 8px;
      font-size: 0.9rem;
      cursor: pointer;
    }
    .btn-download { background: #27ae60; color: #fff; }
    .btn-clear-log { background: #e74c3c; color: #fff; }
    .btn-last-log { background: #3498db; color: #fff; }

    /* Status Badge */
    .status-badge {
      display: inline-block;
      padding: 4px 12px;
      border-radius: 20px;
      font-size: 0.8rem;
      font-weight: 600;
    }
    .status-idle { background: #34495e; }
    .status-running { background: #27ae60; }
    .status-recovery { background: #f39c12; }

    /* PSRAM indicator */
    .psram-badge {
      display: inline-block;
      padding: 2px 8px;
      border-radius: 4px;
      font-size: 0.7rem;
      background: #9b59b6;
      margin-left: 8px;
    }

    /* Idle message */
    .idle-message {
      text-align: center;
      padding: 40px 20px;
      color: #888;
    }
    .idle-message h3 {
      font-size: 1.2rem;
      color: #fff;
      margin-bottom: 8px;
    }
  </style>
</head>
<body>
  <div class="container">
    <h1>Yogurt Maker</h1>

    <!-- Recovery Banner (hidden by default) -->
    <div id="recoveryBanner" class="recovery-banner" style="display: none;">
      <h2>Power Recovery Available</h2>
      <p id="recoveryInfo">Previous run interrupted at stage</p>
      <div class="recovery-buttons">
        <button class="btn-resume" onclick="resumeProcess()">Resume</button>
        <button class="btn-clear" onclick="clearRecovery()">Start Fresh</button>
      </div>
    </div>

    <!-- Tabs -->
    <div class="tabs">
      <button class="tab active" onclick="showTab('status')">Status</button>
      <button class="tab" onclick="showTab('chart')">Chart</button>
      <button class="tab" onclick="showTab('log')">Log</button>
    </div>

    <!-- Status Tab -->
    <div id="statusTab" class="tab-content active">
      <div class="card">
        <div class="temp-display">
          <span class="temp-value" id="currentTemp">--</span>
          <span class="temp-unit">°F</span>
          <div class="target-temp" id="targetTemp"></div>
        </div>
      </div>

      <div class="card">
        <div class="stage-info">
          <div class="stage-name" id="stageName">Ready</div>
          <div class="stage-progress" id="stageProgress"></div>
          <div class="time-remaining" id="timeRemaining"></div>
          <div class="heater-status">
            <div class="heater-indicator" id="heaterIndicator"></div>
            <span id="heaterText">Heater Off</span>
          </div>
        </div>
      </div>

      <div class="card">
        <div class="controls">
          <button class="btn btn-start" id="btnStart" onclick="startProcess()">Start</button>
          <button class="btn btn-stop" id="btnStop" onclick="stopProcess()" disabled>Stop</button>
          <button class="btn btn-prev" id="btnPrev" onclick="prevStage()" disabled>Previous</button>
          <button class="btn btn-skip" id="btnSkip" onclick="skipStage()" disabled>Next</button>
        </div>
      </div>
    </div>

    <!-- Chart Tab -->
    <div id="chartTab" class="tab-content">
      <div class="card">
        <div class="stats">
          <div class="stat">
            <div class="stat-value" id="statMin">--</div>
            <div class="stat-label">Min °F</div>
          </div>
          <div class="stat">
            <div class="stat-value" id="statMax">--</div>
            <div class="stat-label">Max °F</div>
          </div>
          <div class="stat">
            <div class="stat-value" id="statAvg">--</div>
            <div class="stat-label">Avg °F</div>
          </div>
          <div class="stat">
            <div class="stat-value" id="statPoints">0</div>
            <div class="stat-label">Points</div>
          </div>
        </div>
        <div class="chart-container">
          <canvas id="tempChart"></canvas>
        </div>
        <div id="chartIdle" class="idle-message">
          <h3>No Data Yet</h3>
          <p>Start a process to begin logging</p>
        </div>
      </div>
    </div>

    <!-- Log Tab -->
    <div id="logTab" class="tab-content">
      <div class="card">
        <div class="log-info">
          <div class="row">
            <span class="label">Log Entries</span>
            <span class="value" id="logCount">0</span>
          </div>
          <div class="row">
            <span class="label">Duration</span>
            <span class="value" id="logDuration">0 min</span>
          </div>
          <div class="row">
            <span class="label">Storage</span>
            <span class="value" id="logStorage">RAM</span>
          </div>
        </div>

        <div class="log-actions">
          <button class="btn-download" onclick="downloadLog()">Download CSV</button>
          <button class="btn-clear-log" onclick="clearLog()">Clear</button>
        </div>
        <div class="log-actions" style="margin-top: 10px;">
          <button class="btn-last-log" onclick="downloadLastLog()">Download Previous Run</button>
        </div>
      </div>
    </div>
  </div>

  <script>
    let chart = null;
    let currentTab = 'status';
    let statusInterval = null;
    let chartInterval = null;
    let logData = null;

    // Tab switching
    function showTab(tab) {
      document.querySelectorAll('.tab').forEach(t => t.classList.remove('active'));
      document.querySelectorAll('.tab-content').forEach(t => t.classList.remove('active'));
      document.querySelector(`.tab:nth-child(${tab === 'status' ? 1 : tab === 'chart' ? 2 : 3})`).classList.add('active');
      document.getElementById(tab + 'Tab').classList.add('active');
      currentTab = tab;

      if (tab === 'chart') {
        fetchLogData();
      }
    }

    // Fetch and display status
    async function fetchStatus() {
      try {
        const response = await fetch('/api/status');
        const data = await response.json();
        updateStatusDisplay(data);

        // Check for recovery
        if (data.recoveryAvailable && !data.running) {
          fetchRecoveryInfo();
        } else {
          document.getElementById('recoveryBanner').style.display = 'none';
        }
      } catch (e) {
        console.error('Status fetch error:', e);
      }
    }

    // Fetch recovery info
    async function fetchRecoveryInfo() {
      try {
        const response = await fetch('/api/recovery');
        const data = await response.json();
        if (data.available) {
          document.getElementById('recoveryBanner').style.display = 'block';
          const elapsed = formatTime(data.elapsed);
          document.getElementById('recoveryInfo').textContent =
            `Interrupted at: ${data.stageName} (${elapsed} elapsed)`;
        }
      } catch (e) {
        console.error('Recovery fetch error:', e);
      }
    }

    // Update status display
    function updateStatusDisplay(data) {
      document.getElementById('currentTemp').textContent = data.temp.toFixed(1);

      if (data.running) {
        document.getElementById('targetTemp').innerHTML =
          `Target: <span>${data.targetTemp.toFixed(0)}°F</span>`;
        document.getElementById('stageName').textContent = data.stageName;
        document.getElementById('stageProgress').textContent =
          `Stage ${data.stage + 1} of ${data.totalStages}`;

        if (data.duration > 0) {
          const remaining = Math.max(0, data.duration - data.elapsed);
          document.getElementById('timeRemaining').textContent = formatTime(remaining);
        } else {
          document.getElementById('timeRemaining').textContent =
            data.stageType === 'heat' ? 'Heating...' :
            data.stageType === 'cool' ? 'Cooling...' :
            data.stageType === 'wait' ? 'Waiting...' : '';
        }

        document.getElementById('btnStart').disabled = true;
        document.getElementById('btnStop').disabled = false;
        document.getElementById('btnPrev').disabled = false;
        document.getElementById('btnSkip').disabled = false;
      } else {
        document.getElementById('targetTemp').innerHTML = '';
        document.getElementById('stageName').textContent = 'Ready';
        document.getElementById('stageProgress').textContent = '';
        document.getElementById('timeRemaining').textContent = '';

        document.getElementById('btnStart').disabled = false;
        document.getElementById('btnStop').disabled = true;
        document.getElementById('btnPrev').disabled = true;
        document.getElementById('btnSkip').disabled = true;
      }

      const heaterIndicator = document.getElementById('heaterIndicator');
      const heaterText = document.getElementById('heaterText');
      if (data.heaterOn) {
        heaterIndicator.classList.add('on');
        heaterText.textContent = 'Heater ON';
      } else {
        heaterIndicator.classList.remove('on');
        heaterText.textContent = 'Heater Off';
      }
    }

    // Fetch log data
    async function fetchLogData() {
      try {
        const response = await fetch('/api/log');
        logData = await response.json();
        updateChart();
        updateLogInfo();
      } catch (e) {
        console.error('Log fetch error:', e);
      }
    }

    // Update chart
    function updateChart() {
      const chartIdle = document.getElementById('chartIdle');
      const chartCanvas = document.getElementById('tempChart');

      if (!logData || logData.count === 0) {
        chartIdle.style.display = 'block';
        chartCanvas.style.display = 'none';
        document.getElementById('statMin').textContent = '--';
        document.getElementById('statMax').textContent = '--';
        document.getElementById('statAvg').textContent = '--';
        document.getElementById('statPoints').textContent = '0';
        return;
      }

      chartIdle.style.display = 'none';
      chartCanvas.style.display = 'block';

      const labels = [];
      const temps = [];
      const heaterPoints = [];
      let minTemp = 999, maxTemp = -999, sumTemp = 0;

      logData.data.forEach((entry, i) => {
        const timeMin = entry[0] / 60000;
        labels.push(timeMin.toFixed(1));
        temps.push(entry[1]);

        if (entry[2]) {
          heaterPoints.push({ x: timeMin, y: entry[1] });
        }

        if (entry[1] < minTemp) minTemp = entry[1];
        if (entry[1] > maxTemp) maxTemp = entry[1];
        sumTemp += entry[1];
      });

      const avgTemp = sumTemp / logData.count;

      document.getElementById('statMin').textContent = minTemp.toFixed(1);
      document.getElementById('statMax').textContent = maxTemp.toFixed(1);
      document.getElementById('statAvg').textContent = avgTemp.toFixed(1);
      document.getElementById('statPoints').textContent = logData.count;

      if (chart) {
        chart.data.labels = labels;
        chart.data.datasets[0].data = temps;
        chart.data.datasets[1].data = heaterPoints;
        chart.update('none');
      } else {
        const ctx = document.getElementById('tempChart').getContext('2d');
        chart = new Chart(ctx, {
          type: 'line',
          data: {
            labels: labels,
            datasets: [
              {
                label: 'Temperature',
                data: temps,
                borderColor: '#4ecdc4',
                backgroundColor: 'rgba(78, 205, 196, 0.1)',
                fill: true,
                tension: 0.3,
                pointRadius: 0,
                borderWidth: 2
              },
              {
                label: 'Heater ON',
                data: heaterPoints,
                type: 'scatter',
                pointBackgroundColor: '#e74c3c',
                pointRadius: 4,
                showLine: false
              }
            ]
          },
          options: {
            responsive: true,
            maintainAspectRatio: false,
            plugins: {
              legend: {
                display: true,
                position: 'top',
                labels: { color: '#888', font: { size: 10 } }
              }
            },
            scales: {
              x: {
                title: { display: true, text: 'Minutes', color: '#888' },
                ticks: { color: '#888', maxTicksLimit: 10 },
                grid: { color: 'rgba(255,255,255,0.05)' }
              },
              y: {
                title: { display: true, text: '°F', color: '#888' },
                ticks: { color: '#888' },
                grid: { color: 'rgba(255,255,255,0.05)' }
              }
            }
          }
        });
      }
    }

    // Update log info
    function updateLogInfo() {
      if (!logData) return;

      document.getElementById('logCount').textContent = logData.count;
      document.getElementById('logStorage').textContent = logData.psram ? 'PSRAM' : 'RAM';

      if (logData.count > 0) {
        const lastEntry = logData.data[logData.count - 1];
        const durationMin = lastEntry[0] / 60000;
        document.getElementById('logDuration').textContent =
          durationMin < 60 ? `${durationMin.toFixed(1)} min` :
          `${(durationMin / 60).toFixed(1)} hr`;
      } else {
        document.getElementById('logDuration').textContent = '0 min';
      }
    }

    // Format time
    function formatTime(ms) {
      const totalSeconds = Math.floor(ms / 1000);
      const hours = Math.floor(totalSeconds / 3600);
      const minutes = Math.floor((totalSeconds % 3600) / 60);
      const seconds = totalSeconds % 60;

      if (hours > 0) {
        return `${hours}h ${minutes.toString().padStart(2, '0')}m`;
      } else if (minutes > 0) {
        return `${minutes}m ${seconds.toString().padStart(2, '0')}s`;
      } else {
        return `${seconds}s`;
      }
    }

    // Control functions
    async function startProcess() {
      await fetch('/api/start', { method: 'POST' });
      fetchStatus();
    }

    async function resumeProcess() {
      await fetch('/api/resume', { method: 'POST' });
      document.getElementById('recoveryBanner').style.display = 'none';
      fetchStatus();
    }

    async function clearRecovery() {
      await fetch('/api/clearrecovery', { method: 'POST' });
      document.getElementById('recoveryBanner').style.display = 'none';
      fetchStatus();
    }

    async function stopProcess() {
      if (confirm('Stop the yogurt process?')) {
        await fetch('/api/stop', { method: 'POST' });
        fetchStatus();
      }
    }

    async function skipStage() {
      await fetch('/api/skip', { method: 'POST' });
      fetchStatus();
    }

    async function prevStage() {
      await fetch('/api/prev', { method: 'POST' });
      fetchStatus();
    }

    function downloadLog() {
      window.location.href = '/api/log.csv';
    }

    function downloadLastLog() {
      window.location.href = '/api/lastlog.csv';
    }

    async function clearLog() {
      if (confirm('Clear the temperature log?')) {
        await fetch('/api/clearlog', { method: 'POST' });
        fetchLogData();
      }
    }

    // Initial load and intervals
    fetchStatus();
    statusInterval = setInterval(fetchStatus, 2000);

    // Refresh chart when visible
    setInterval(() => {
      if (currentTab === 'chart') {
        fetchLogData();
      }
    }, 15000);
  </script>
</body>
</html>
)rawliteral";

#endif
