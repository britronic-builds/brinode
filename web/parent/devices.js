// Page in the parent area: find and connect LEGO devices and change their settings. Messages
// "x.brinode.…", see docs/device-api.md.

import { TEXTS } from "./texts.js";

const PREFIX = "x.brinode.";
const PICTURES = {
  train: "🚂",
  remote: "🎮",
  car: "🚗",
  truck: "🚚",
  ship: "🚢",
  plane: "✈️",
  rocket: "🚀",
  robot: "🤖",
};
const LIMIT_STEP = 5;
const LIMIT_LOW = 10;
const REMOTE_STEPS = [5, 10, 20, 25];
const SEARCHING_MS = 1000;
const QUIET_MS = 2500;

const STYLE = `
.lpu-devices section { margin-block: 16px; padding: 16px; border: 3px solid #cfd8dc; border-radius: 18px; }
.lpu-devices h2 { margin: 0 0 8px; }
.lpu-devices h3 { margin: 16px 0 8px; font-size: 17px; }
.lpu-row { display: flex; flex-wrap: wrap; align-items: center; gap: 12px; margin-block: 8px; }
.lpu-row > :first-child:not(button) { min-width: 180px; }
.lpu-devices input, .lpu-devices select {
  min-height: 64px; padding: 8px 16px; border: 3px solid #b0bec5; border-radius: 14px;
  background: #fff; color: inherit; font: inherit; max-width: 100%;
  user-select: text; -webkit-user-select: text;
}
.lpu-devices output { min-width: 72px; text-align: center; font-size: 22px; font-weight: 700; }
.lpu-picture { min-width: 68px; font-size: 30px; line-height: 1; padding: 8px; }
.lpu-devices .lpu-danger { border-color: #c62828; color: #c62828; }
.lpu-problem { min-height: 1.4em; font-weight: 700; color: #c62828; }
`;

function h(tag, props = {}, ...children) {
  const element = document.createElement(tag);
  for (const [name, value] of Object.entries(props)) {
    if (name === "onTap") element.addEventListener("click", value);
    else if (name === "onChange") element.addEventListener("change", value);
    else if (value === true) element.setAttribute(name, "");
    else if (value !== false && value !== undefined) element.setAttribute(name, value);
  }
  element.append(...children);
  return element;
}

/** Fills the container. The returned function ends everything. */
export function openDevices(container, { runtime, lang }) {
  const texts = TEXTS[lang];
  let state;
  let timer;
  let closed = false;
  /** Counts the changes: a state that was asked for before the last one is out of date. */
  let changes = 0;
  /** The device whose "forget" has been tapped once. */
  let forgetting;
  let pressed = false;
  /** What each part was made from. */
  const shown = new Map();

  const problem = h("p", { class: "lpu-problem", role: "status" });
  const search = h("section", { "data-part": "search" });
  const devices = h("div", { "data-part": "devices" });
  const volume = h("div", { "data-part": "volume" });
  const page = h(
    "div",
    { class: "lpu-devices" },
    h("style", {}, STYLE),
    problem,
    search,
    devices,
    volume,
    h("p", {}, texts.more),
    h(
      "p",
      {},
      h("a", { href: "/diag", target: "_blank" }, texts.diag),
      " · ",
      h("a", { href: "/update", target: "_blank" }, texts.update),
    ),
  );
  container.append(page);

  const ask = (type, content = {}) => runtime.request({ t: PREFIX + type, ...content });
  const say = ({ code }) => (problem.textContent = texts.errors[code] ?? texts.failed);

  // --- Exchange with the device ---------------------------------------------------------

  let reading = false;
  async function refresh() {
    clearTimeout(timer);
    // Never two at once: the device has little room for waiting messages.
    if (closed || reading) return;
    reading = true;
    const before = changes;
    try {
      const answer = await ask("get");
      if (before === changes) {
        state = answer;
        if (problem.dataset.connection) {
          delete problem.dataset.connection;
          problem.textContent = "";
        }
        draw();
      }
    } catch (error) {
      if (!closed) {
        say(error);
        problem.dataset.connection = "lost";
      }
    }
    reading = false;
    if (closed) return;
    const wait = before !== changes ? 0 : state?.searching ? SEARCHING_MS : QUIET_MS;
    clearTimeout(timer);
    timer = setTimeout(refresh, wait);
  }

  async function change(type, content) {
    changes++;
    problem.textContent = "";
    delete problem.dataset.connection;
    try {
      await ask(type, content);
    } catch (error) {
      say(error);
      // What was typed or chosen is not what the device has.
      shown.clear();
    }
    changes++;
    refresh();
  }

  // --- Drawing --------------------------------------------------------------------------

  const button = (key, label, onTap, props = {}) =>
    h("button", { type: "button", class: "kb-button", "data-key": key, onTap, ...props }, label);
  const chosen = (on) => ({ "aria-pressed": String(on) });

  /** Replaces a part if it is different, but nothing that is being used. */
  function fill(part, data, create) {
    const key = JSON.stringify(data);
    if (shown.get(part) === key) return;
    const focused = part.contains(document.activeElement) ? document.activeElement : undefined;
    if (pressed || focused?.matches("input, select")) return; // with the next state
    shown.set(part, key);
    part.replaceChildren(...create());
    const again = focused?.dataset.key;
    if (again)
      part.querySelector(`[data-key="${CSS.escape(again)}"]`)?.focus({ preventScroll: true });
  }

  function draw() {
    if (!state) return;
    const { searching, found } = state;
    fill(search, { searching, found }, () => drawSearch(searching, found));
    fill(devices, [state.devices, state.targets, forgetting], () =>
      state.devices.length ? state.devices.map(drawDevice) : [h("p", {}, texts.noDevices)],
    );
    fill(volume, state.volume, () => (state.volume === undefined ? [] : [drawVolume()]));
  }

  function drawSearch(searching, found) {
    const rows = found.map(({ name, kind, state: now }, index) => {
      const picture = { hub: PICTURES.train, remote: PICTURES.remote }[kind] ?? "❔";
      const connect = () => change("connect", { index, name });
      return h(
        "div",
        { class: "lpu-row", "data-found": name },
        h("strong", {}, `${picture} ${name || texts.unknown}`),
        now === "found" || now === "failed"
          ? button(`connect-${index}`, texts.found[now], connect)
          : h("span", {}, texts.found[now]),
      );
    });
    const status = searching ? (rows.length ? texts.searching : texts.nothingFound) : "";
    return [
      h("p", {}, texts.searchHint),
      button("search", searching ? texts.stopSearch : texts.search, () =>
        change("search", { on: !searching }),
      ),
      ...rows,
      h("p", {}, status),
    ];
  }

  function drawDevice(device) {
    const { id, kind, name, symbol, online, battery } = device;
    const set = (content) => change("device", { device: id, ...content });
    const facts = [online ? texts.online : texts.offline];
    if (battery !== undefined) facts.push(`${texts.battery} ${battery} %`);
    const rename = ({ target }) => {
      target.blur();
      set({ name: target.value });
    };
    const pictures = Object.entries(PICTURES).map(([key, picture]) =>
      button(`${id}-${key}`, picture, () => set({ symbol: key }), {
        class: "kb-button lpu-picture",
        "aria-label": texts.pictures[key],
        ...chosen(key === symbol),
      }),
    );
    const forget = () => {
      if (forgetting !== id) {
        forgetting = id;
        draw();
        return;
      }
      forgetting = undefined;
      change("forget", { device: id });
    };
    return h(
      "section",
      { "data-device": id },
      h("h2", {}, `${PICTURES[symbol]} ${name}`),
      h("p", {}, facts.join(" · ")),
      h(
        "label",
        { class: "lpu-row" },
        h("span", {}, texts.name),
        // The device stores 31 bytes.
        h("input", { value: name, maxlength: "24", enterkeyhint: "done", onChange: rename }),
      ),
      h("h3", {}, texts.picture),
      h("div", { class: "lpu-row" }, ...pictures),
      ...(kind === "remote"
        ? drawRemote(device, set)
        : [...drawLocomotive(device, set), ...drawMotors(device)]),
      h(
        "div",
        { class: "lpu-row" },
        button(`${id}-forget`, forgetting === id ? texts.reallyForget : texts.forget, forget, {
          class: "kb-button lpu-danger",
        }),
      ),
    );
  }

  function drawMotors({ motors, name }) {
    const rows = motors.map((motor) => {
      const { id, port, max } = motor;
      const label = motors.length > 1 ? `${texts.motor} ${port}` : texts.motor;
      const stepper = (sign, says, next) =>
        button(
          `${id}${sign}`,
          sign,
          () => {
            // Shown at once, so that the next tap goes on from here.
            motor.max = next;
            draw();
            change("motor", { motor: id, max: next });
          },
          {
            "aria-label": `${name}, ${label}: ${says}`,
            disabled: next === max,
          },
        );
      return h(
        "div",
        { class: "lpu-row", "data-motor": id },
        h("span", {}, label),
        stepper("−", texts.slower, Math.max(LIMIT_LOW, max - LIMIT_STEP)),
        h("output", {}, `${max} %`),
        stepper("+", texts.faster, Math.min(100, max + LIMIT_STEP)),
      );
    });
    return [
      h("h3", {}, texts.maxSpeed),
      h("p", {}, rows.length ? texts.maxHint : texts.noMotors),
      ...rows,
    ];
  }

  function drawRemote({ id, sides, step, greenStops }, set) {
    const nameOf = (owner) => state.devices.find((it) => it.id === owner)?.name ?? "";
    const rows = sides.map(({ target, owner }, side) => {
      const options = state.targets.map((it) => [
        it.id,
        [nameOf(it.owner), `${texts[it.kind]} ${it.port}`].filter(Boolean).join(", "),
      ]);
      if (target && !options.some(([key]) => key === target)) options.push([target, nameOf(owner)]);
      const choose = ({ target: list }) => {
        list.blur(); // nothing is drawn again while it has the focus
        set({ side, target: list.value || null });
      };
      return h(
        "label",
        { class: "lpu-row" },
        h("span", {}, `${texts.side} ${"AB"[side]}`),
        h(
          "select",
          { "data-key": `${id}-side-${side}`, onChange: choose },
          ...[["", texts.nothing], ...options].map(([value, label]) =>
            h("option", { value, selected: value === (target ?? "") }, label),
          ),
        ),
      );
    });
    const steps = [...new Set([...REMOTE_STEPS, step])].sort((a, b) => a - b);
    return [
      ...rows,
      h("h3", {}, texts.step),
      h(
        "div",
        { class: "lpu-row" },
        ...steps.map((it) =>
          button(`${id}-step-${it}`, `${it} %`, () => set({ step: it }), chosen(it === step)),
        ),
      ),
      h(
        "div",
        { class: "lpu-row" },
        button(
          `${id}-green`,
          texts.green,
          () => set({ greenStops: !greenStops }),
          chosen(greenStops),
        ),
      ),
    ];
  }

  function drawVolume() {
    const choices = texts.volumes.map((label, value) =>
      button(`volume-${value}`, label, () => change("volume", { volume: value }), {
        ...chosen(value === state.volume),
      }),
    );
    return h("section", {}, h("h2", {}, texts.volume), h("div", { class: "lpu-row" }, ...choices));
  }

  /** The device plays the horn or whistle at once, also when the chosen one is tapped again. */
  function drawLocomotive({ id, locomotive }, set) {
    if (locomotive === undefined) return [];
    const choices = Object.entries(texts.locomotives).map(([key, label]) =>
      button(`${id}-${key}`, label, () => set({ locomotive: key }), {
        ...chosen(key === locomotive),
      }),
    );
    return [
      h("h3", {}, texts.locomotive),
      h("p", {}, texts.locomotiveHint),
      h("div", { class: "lpu-row", "data-part": "locomotive" }, ...choices),
    ];
  }

  // A button must not vanish while a finger is on it.
  const press = () => (pressed = true);
  const release = () => setTimeout(() => (pressed = false), 50); // the click comes a little later
  page.addEventListener("pointerdown", press);
  page.addEventListener("click", () => (pressed = false), true);
  for (const type of ["pointerup", "pointercancel"]) window.addEventListener(type, release);

  refresh();
  return () => {
    closed = true;
    clearTimeout(timer);
    for (const type of ["pointerup", "pointercancel"]) window.removeEventListener(type, release);
    if (state?.searching) ask("search", { on: false }).catch(() => undefined);
  };
}
