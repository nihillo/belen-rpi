// Usa automáticamente la IP o hostname desde el que se cargó la web
const WS_URL = `ws://${window.location.hostname}:8765`;
let ws;
let currentState = null;

const connStatus = document.getElementById('connStatus');
const stateDisplay = document.getElementById('stateDisplay');
const toggleBtn = document.getElementById('toggleBtn');
const shutdownBtn = document.getElementById('shutdownBtn');
const actionStatus = document.getElementById('actionStatus');
let shutdownPending = false;
let shutdownPressInFlight = false;
let shutdownPressCount = 0;
let shutdownResetTimer;

const SHUTDOWN_PRESS_TIMEOUT_MS = 1000;

toggleBtn.addEventListener('click', toggleState);
shutdownBtn.addEventListener('click', requestShutdown);

function connect() {
  ws = new WebSocket(WS_URL);

  ws.onopen = () => {
    connStatus.textContent = '🟢 Conectado en tiempo real';
    toggleBtn.disabled = false;
    shutdownBtn.disabled = false;
  };

  ws.onmessage = (event) => {
    const data = JSON.parse(event.data);
    if (data.type === 'STATE_UPDATE') {
      currentState = data.state;
      updateUI();
    } else if (data.type === 'SHUTDOWN_ACCEPTED') {
      clearTimeout(shutdownResetTimer);
      shutdownPending = true;
      shutdownPressInFlight = false;
      actionStatus.textContent = 'Apagando la Raspberry...';
      toggleBtn.disabled = true;
      shutdownBtn.disabled = true;
    } else if (data.type === 'SHUTDOWN_PROGRESS') {
      shutdownPressInFlight = false;
      shutdownPressCount = data.count;
      shutdownBtn.disabled = false;
      actionStatus.textContent = `Pulsación ${shutdownPressCount} de 5. Continúa antes de 1 segundo.`;
      clearTimeout(shutdownResetTimer);
      shutdownResetTimer = setTimeout(() => {
        shutdownPressCount = 0;
        toggleBtn.disabled = false;
        actionStatus.textContent = 'Tiempo agotado; la cuenta se ha reiniciado.';
      }, SHUTDOWN_PRESS_TIMEOUT_MS);
    } else if (data.type === 'SHUTDOWN_ERROR') {
      shutdownPending = false;
      shutdownPressInFlight = false;
      shutdownPressCount = 0;
      clearTimeout(shutdownResetTimer);
      actionStatus.textContent = 'No se pudo apagar la Raspberry. Comprueba los permisos del servidor o inténtalo de nuevo.';
      toggleBtn.disabled = false;
      shutdownBtn.disabled = false;
    }
  };

  ws.onclose = () => {
    connStatus.textContent = shutdownPending
      ? '🔴 Raspberry apagándose'
      : '🔴 Desconectado. Reintentando...';
    toggleBtn.disabled = true;
    shutdownBtn.disabled = true;
    stateDisplay.textContent = '-';
    shutdownPressInFlight = false;
    shutdownPressCount = 0;
    clearTimeout(shutdownResetTimer);
    if (!shutdownPending) {
      actionStatus.textContent = '';
    }
    if (!shutdownPending) {
      setTimeout(connect, 2000); // Reconexión automática cada 2s
    }
  };

  ws.onerror = () => ws.close();
}

function updateUI() {
  stateDisplay.textContent = currentState;
  stateDisplay.className = `state-badge state-${currentState}`;
  toggleBtn.textContent = currentState === 'OFF' ? 'Encender (ON)' : 'Apagar (OFF)';
}

function toggleState() {
  if (ws && ws.readyState === WebSocket.OPEN) {
    shutdownPressCount = 0;
    clearTimeout(shutdownResetTimer);
    actionStatus.textContent = '';
    // No cambiamos la UI de forma optimista; esperamos confirmación síncrona del servidor
    ws.send(JSON.stringify({ action: 'TOGGLE' }));
  }
}

function requestShutdown() {
  if (!ws || ws.readyState !== WebSocket.OPEN || shutdownPending || shutdownPressInFlight) return;

  clearTimeout(shutdownResetTimer);
  shutdownPressInFlight = true;
  toggleBtn.disabled = true;
  shutdownBtn.disabled = true;
  ws.send(JSON.stringify({ action: 'SHUTDOWN_PRESS' }));
}

connect();

if ('serviceWorker' in navigator) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('./sw.js')
    .then((registration) => {
      console.log('Service worker registrado');
    })
    .catch((error) => {
      console.error(' Error al registrar el Service Worker', error);
    })
  })
}