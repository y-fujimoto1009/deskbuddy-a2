import {flash} from "./vendor/esp-web-tools-10.5.2.bundle.js";

const button = document.querySelector("#install");
const status = document.querySelector("#status");
button.addEventListener("click", async () => {
  if (!navigator.serial) {
    status.textContent = "パソコンのChromeまたはEdgeで開いてください。";
    return;
  }
  button.disabled = true;
  try {
    const port = await navigator.serial.requestPort({filters: [{usbVendorId: 0x303a, usbProductId: 0x1001}]});
    const url = new URL("./manifest.json", location.href);
    const response = await fetch(url);
    if (!response.ok) throw new Error("書き込みデータを取得できませんでした。");
    const manifest = await response.json();
    status.textContent = "本体と接続しています…";
    let finished = false;
    let error;
    await flash(state => {
      if (state.state === "writing") status.textContent = "書き込み中 " + Math.round(state.details.percentage) + "%";
      if (state.state === "error") error = state.message;
      if (state.state === "finished") finished = true;
    }, port, url.href, manifest, false);
    if (!finished) throw new Error(error || "書き込みを完了できませんでした。");
    status.textContent = "書き込みました。本体が起動したら「Wi-Fiの設定に進む」を開いてください。";
  } catch (e) {
    status.textContent = e.name === "NotFoundError" ? "USBポートの選択をキャンセルしました。" : e.message;
  } finally {
    button.disabled = false;
  }
});
