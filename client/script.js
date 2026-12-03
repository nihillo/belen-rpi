// Usa automáticamente la IP o hostname desde el que se cargó la web
const WS_URL = `ws://${window.location.hostname}:8765`;
let ws;
let currentState = null;

const connStatus = document.getElementById('connStatus');
const stateDisplay = document.getElementById('stateDisplay');
const toggleBtn = document.getElementById('toggleBtn');

toggleBtn.addEventListener('click', toggleState);

function connect() {
  ws = new WebSocket(WS_URL);

  ws.onopen = () => {
    connStatus.textContent = '🟢 Conectado en tiempo real';
    toggleBtn.disabled = false;
  };

  ws.onmessage = (event) => {
    const data = JSON.parse(event.data);
    if (data.type === 'STATE_UPDATE') {
      currentState = data.state;
      updateUI();
    }
  };

  ws.onclose = () => {
    connStatus.textContent = '🔴 Desconectado. Reintentando...';
    toggleBtn.disabled = true;
    stateDisplay.textContent = '-';
    setTimeout(connect, 2000); // Reconexión automática cada 2s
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
    // No cambiamos la UI de forma optimista; esperamos confirmación síncrona del servidor
    ws.send(JSON.stringify({ action: 'TOGGLE' }));
  }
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