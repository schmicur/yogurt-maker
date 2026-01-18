#ifndef WEBPAGE_H
#define WEBPAGE_H

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Yogurt Maker</title>
    <style>
        * {
            box-sizing: border-box;
            margin: 0;
            padding: 0;
        }
        body {
            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
            background: #1a1a2e;
            color: #eee;
            min-height: 100vh;
            padding: 20px;
        }
        .container {
            max-width: 400px;
            margin: 0 auto;
        }
        h1 {
            text-align: center;
            font-size: 1.5rem;
            margin-bottom: 20px;
            color: #888;
        }
        .temp-display {
            background: #16213e;
            border-radius: 16px;
            padding: 30px;
            text-align: center;
            margin-bottom: 20px;
        }
        .temp-value {
            font-size: 4rem;
            font-weight: bold;
            color: #fff;
        }
        .temp-value.heating {
            color: #ff6b6b;
        }
        .temp-unit {
            font-size: 1.5rem;
            color: #888;
        }
        .heater-status {
            margin-top: 10px;
            font-size: 0.9rem;
        }
        .heater-on {
            color: #ff6b6b;
        }
        .heater-off {
            color: #666;
        }
        .stage-card {
            background: #16213e;
            border-radius: 16px;
            padding: 20px;
            margin-bottom: 20px;
        }
        .stage-header {
            display: flex;
            justify-content: space-between;
            align-items: center;
            margin-bottom: 15px;
        }
        .stage-number {
            background: #0f3460;
            padding: 5px 12px;
            border-radius: 20px;
            font-size: 0.85rem;
        }
        .stage-name {
            font-size: 1.3rem;
            font-weight: 600;
        }
        .target-temp {
            color: #888;
            margin-bottom: 15px;
        }
        .progress-bar {
            background: #0f3460;
            border-radius: 10px;
            height: 8px;
            overflow: hidden;
            margin-bottom: 10px;
        }
        .progress-fill {
            background: linear-gradient(90deg, #4facfe, #00f2fe);
            height: 100%;
            border-radius: 10px;
            transition: width 0.5s ease;
        }
        .time-remaining {
            text-align: center;
            color: #888;
            font-size: 0.9rem;
        }
        .idle-message {
            text-align: center;
            color: #666;
            padding: 20px;
        }
        .controls {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 10px;
        }
        .btn {
            padding: 15px;
            border: none;
            border-radius: 12px;
            font-size: 1rem;
            font-weight: 600;
            cursor: pointer;
            transition: transform 0.1s, opacity 0.2s;
        }
        .btn:active {
            transform: scale(0.98);
        }
        .btn:disabled {
            opacity: 0.5;
            cursor: not-allowed;
        }
        .btn-start {
            background: linear-gradient(135deg, #11998e, #38ef7d);
            color: #fff;
            grid-column: span 2;
        }
        .btn-stop {
            background: linear-gradient(135deg, #eb3349, #f45c43);
            color: #fff;
        }
        .btn-skip {
            background: linear-gradient(135deg, #4facfe, #00f2fe);
            color: #fff;
        }
        .btn-prev {
            background: linear-gradient(135deg, #667eea, #764ba2);
            color: #fff;
        }
        .status-idle .running-controls,
        .status-running .idle-controls {
            display: none;
        }
        .status-running {
            grid-template-columns: 1fr 1fr 1fr;
        }
        .error {
            background: #3d1515;
            color: #ff6b6b;
            padding: 15px;
            border-radius: 12px;
            text-align: center;
            margin-bottom: 20px;
        }
        .hidden {
            display: none;
        }
    </style>
</head>
<body>
    <div class="container">
        <h1>Yogurt Maker</h1>

        <div id="error" class="error hidden"></div>

        <div class="temp-display">
            <span id="temp" class="temp-value">--</span><span class="temp-unit">&deg;F</span>
            <div id="heater-status" class="heater-status heater-off">Heater OFF</div>
        </div>

        <div id="stage-card" class="stage-card">
            <div id="stage-info">
                <div class="stage-header">
                    <span id="stage-number" class="stage-number">Stage 1/5</span>
                </div>
                <div id="stage-name" class="stage-name">--</div>
                <div id="target-temp" class="target-temp">Target: --&deg;F</div>
                <div class="progress-bar">
                    <div id="progress-fill" class="progress-fill" style="width: 0%"></div>
                </div>
                <div id="time-remaining" class="time-remaining">--</div>
            </div>
            <div id="idle-message" class="idle-message hidden">
                Process not running.<br>Press Start to begin.
            </div>
        </div>

        <div id="controls" class="controls status-idle">
            <button id="btn-start" class="btn btn-start idle-controls" onclick="sendCommand('start')">Start</button>
            <button id="btn-stop" class="btn btn-stop running-controls" onclick="sendCommand('stop')">Stop</button>
            <button id="btn-prev" class="btn btn-prev running-controls" onclick="sendCommand('prev')">Prev</button>
            <button id="btn-skip" class="btn btn-skip running-controls" onclick="sendCommand('skip')">Next</button>
        </div>
    </div>

    <script>
        function formatTime(ms) {
            if (ms === null || ms === undefined) return '';
            const totalSeconds = Math.floor(ms / 1000);
            const hours = Math.floor(totalSeconds / 3600);
            const minutes = Math.floor((totalSeconds % 3600) / 60);
            const seconds = totalSeconds % 60;

            if (hours > 0) {
                return `${hours}h ${minutes.toString().padStart(2, '0')}m remaining`;
            } else if (minutes > 0) {
                return `${minutes}m ${seconds.toString().padStart(2, '0')}s remaining`;
            } else {
                return `${seconds}s remaining`;
            }
        }

        function updateUI(data) {
            const errorEl = document.getElementById('error');
            errorEl.classList.add('hidden');

            // Temperature
            const tempEl = document.getElementById('temp');
            if (data.temp > -900) {
                tempEl.textContent = data.temp.toFixed(1);
                tempEl.classList.toggle('heating', data.heaterOn);
            } else {
                tempEl.textContent = 'ERR';
            }

            // Heater status
            const heaterEl = document.getElementById('heater-status');
            heaterEl.textContent = data.heaterOn ? 'Heater ON' : 'Heater OFF';
            heaterEl.className = 'heater-status ' + (data.heaterOn ? 'heater-on' : 'heater-off');

            // Controls state
            const controlsEl = document.getElementById('controls');
            controlsEl.className = 'controls ' + (data.running ? 'status-running' : 'status-idle');

            // Stage info
            const stageInfo = document.getElementById('stage-info');
            const idleMsg = document.getElementById('idle-message');

            if (!data.running) {
                stageInfo.classList.add('hidden');
                idleMsg.classList.remove('hidden');
            } else {
                stageInfo.classList.remove('hidden');
                idleMsg.classList.add('hidden');

                document.getElementById('stage-number').textContent = `Stage ${data.stage + 1}/${data.totalStages}`;
                document.getElementById('stage-name').textContent = data.stageName;
                document.getElementById('target-temp').textContent = `Target: ${data.targetTemp.toFixed(0)}\u00B0F`;

                // Progress and time
                const progressEl = document.getElementById('progress-fill');
                const timeEl = document.getElementById('time-remaining');

                if (data.duration > 0) {
                    const progress = Math.min(100, (data.elapsed / data.duration) * 100);
                    progressEl.style.width = progress + '%';
                    const remaining = Math.max(0, data.duration - data.elapsed);
                    timeEl.textContent = formatTime(remaining);
                } else {
                    // Heating, cooling, or waiting stage
                    progressEl.style.width = '0%';
                    if (data.stageType === 'heat') {
                        timeEl.textContent = 'Heating...';
                    } else if (data.stageType === 'cool') {
                        timeEl.textContent = 'Cooling...';
                    } else if (data.stageType === 'wait') {
                        timeEl.textContent = 'Waiting... Press Next when ready';
                    } else {
                        timeEl.textContent = '';
                    }
                }
            }
        }

        function showError(msg) {
            const errorEl = document.getElementById('error');
            errorEl.textContent = msg;
            errorEl.classList.remove('hidden');
        }

        async function fetchStatus() {
            try {
                const response = await fetch('/api/status');
                if (!response.ok) throw new Error('Failed to fetch');
                const data = await response.json();
                updateUI(data);
            } catch (e) {
                showError('Connection lost. Retrying...');
            }
        }

        async function sendCommand(cmd) {
            try {
                const response = await fetch('/api/' + cmd, { method: 'POST' });
                if (response.ok) {
                    fetchStatus();
                }
            } catch (e) {
                showError('Failed to send command');
            }
        }

        // Initial fetch and start polling
        fetchStatus();
        setInterval(fetchStatus, 2000);
    </script>
</body>
</html>
)rawliteral";

#endif
