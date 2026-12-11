const form = document.querySelector("#wifi");
const save = document.querySelector("#save");
const status = document.querySelector("#status");
const disconnect = document.querySelector("#disconnect");
let port;
let reader;
let writer;
let timer;
let handshake;
let onHello;
let onHelloError;
let readTask;

function receive(message) {
  if (message.device === "DeskBuddy" && onHello) {
    onHello();
    onHello = undefined;
    onHelloError = undefined;
  }
  if (message.saved) status.textContent = "保存しました。Wi-Fiへの接続と時刻同期を待っています…";
  if (message.device === "DeskBuddy" && message.connected) {
    status.textContent = "Wi-Fiに接続しました。機器の時計と天気を確認してください。";
  }
  if (message.error) status.textContent = message.error;
}

async function readLines() {
  const decoder = new TextDecoder();
  let buffer = "";
  try {
    while (true) {
      const {value, done} = await reader.read();
      if (done) break;
      buffer += decoder.decode(value, {stream: true});
      let end;
      while ((end = buffer.indexOf("\n")) >= 0) {
        const line = buffer.slice(0, end).trim();
        buffer = buffer.slice(end + 1);
        if (line.startsWith("{")) {
          try { receive(JSON.parse(line)); } catch { /* Ignore incomplete serial diagnostics. */ }
        }
      }
      if (buffer.length > 8192) buffer = "";
    }
  } catch {
    if (port) status.textContent = "USBが切断されました。もう一度接続してください。";
  } finally {
    onHelloError?.(new Error("機器との接続が切れました。"));
    reader.releaseLock();
  }
}

async function send(data) {
  await writer.write(new TextEncoder().encode(JSON.stringify(data) + "\n"));
}

async function closePort() {
  clearInterval(timer);
  timer = undefined;
  onHello = undefined;
  onHelloError = undefined;
  const closing = port;
  port = undefined;
  if (reader) await reader.cancel().catch(() => {});
  await readTask;
  if (writer) writer.releaseLock();
  writer = undefined;
  reader = undefined;
  if (closing) await closing.close().catch(() => {});
  disconnect.hidden = true;
}

form.addEventListener("submit", async event => {
  event.preventDefault();
  if (!navigator.serial) {
    status.textContent = "PC版ChromeまたはEdgeで開いてください。";
    return;
  }
  const encoder = new TextEncoder();
  if (encoder.encode(document.querySelector("#ssid").value).length > 32 ||
      encoder.encode(document.querySelector("#password").value).length > 64) {
    status.textContent = "Wi-Fi名は32バイト、パスワードは64バイト以内で入力してください。";
    return;
  }
  save.disabled = true;
  try {
    await closePort();
    port = await navigator.serial.requestPort();
    await port.open({baudRate: 115200});
    reader = port.readable.getReader();
    writer = port.writable.getWriter();
    readTask = readLines();
    status.textContent = "DESK Buddyとの接続を確認しています…";
    handshake = new Promise((resolve, reject) => {
      onHello = resolve;
      onHelloError = reject;
    });
    const retry = setInterval(() => send({cmd: "hello"}).catch(() => {}), 800);
    const timeout = setTimeout(() => onHelloError?.(new Error("DESK Buddyが応答しません。書き込み後にRESETを押して再接続してください。")), 10000);
    try {
      await send({cmd: "hello"});
      await handshake;
    } finally {
      clearInterval(retry);
      clearTimeout(timeout);
    }
    await send({
      cmd: "wifi",
      ssid: document.querySelector("#ssid").value,
      password: document.querySelector("#password").value
    });
    document.querySelector("#password").value = "";
    timer = setInterval(() => send({cmd: "status"}).catch(() => {}), 2500);
    disconnect.hidden = false;
  } catch (error) {
    await closePort();
    status.textContent = error.name === "NotFoundError" ? "USB接続をキャンセルしました。" : error.message;
  } finally {
    save.disabled = false;
  }
});

disconnect.addEventListener("click", async () => {
  await closePort();
  status.textContent = "USB接続を閉じました。";
});
