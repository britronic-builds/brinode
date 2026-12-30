// Start of the page on the device: the editor of BriCode, and our own pages in its parent area.
// firmware/scripts/update_web.py puts it in place of BriCode' own index.js.

import { mountEditor, WebSocketRuntime } from "./bricode.js";

const path = document.querySelector('meta[name="bricode-socket"]')?.content;
const address = new URL(path ?? "/ws", location.href);
address.protocol = address.protocol === "https:" ? "wss:" : "ws:";

/** Loaded only when parents open it: children should not have to wait for it. */
const devices = {
  id: "devices",
  title: { de: "Züge und Fernbedienungen", en: "Trains and remote controls" },
  open(container, context) {
    let left = false;
    let leave;
    import("./parent/devices.js").then(
      ({ openDevices }) => {
        if (!left) leave = openDevices(container, context);
      },
      () => {
        container.textContent =
          context.lang === "de"
            ? "Die Seite lässt sich gerade nicht laden."
            : "The page cannot be loaded right now.";
      },
    );
    return () => {
      left = true;
      leave?.();
    };
  },
};

mountEditor(document.body, { runtime: new WebSocketRuntime(address), parentPages: [devices] });
