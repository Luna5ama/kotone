import { createContext, useCallback, useContext, useEffect, useLayoutEffect, useRef, useState } from "react";
import { Dropdown, MenuItem, MenuList, Option, OptionGroup } from "@fluentui/react-components";
import { ArrowResetRegular, ArrowSwapRegular, AddRegular } from "@fluentui/react-icons";
import { t } from "./text.js";

// Avoid native <select> popups. They live outside the WebView and can vanish
// when an earlier pointer gesture hands keyboard focus back to the host.
export function Choice({ label, value, options, onChange, wide = false }) {
  const [open, setOpen] = useState(false);
  const selected = String(value);
  const current = options.find((o) => String(o.value) === selected)?.label;
  const groups = Map.groupBy(options, (o) => o.group);
  const option = (o) => (
    <Option key={o.value} value={String(o.value)} data-choice={o.value} text={o.label}>
      {o.label}
    </Option>
  );
  return (
    <Dropdown
      className="kr-choice"
      aria-label={label}
      data-value={selected}
      title={current}
      size="small"
      value={current ?? selected}
      selectedOptions={[selected]}
      open={open}
      onOpenChange={(_, d) => setOpen(d.open)}
      onOptionSelect={(_, d) => {
        if (d.optionValue !== undefined) onChange(d.optionValue);
      }}
      listbox={{ className: "kr-options", style: {
        maxHeight: "min(340px, 48vh)",
        minWidth: wide ? "min(260px, 80vw)" : "136px",
      } }}
      positioning={{ autoSize: "height", fallbackPositions: ["above-start", "below-end", "above-end"] }}
    >
      {[...groups].map(([group, items]) => group ?
        <OptionGroup key={group} label={group}>{items.map(option)}</OptionGroup> : items.map(option))}
    </Dropdown>
  );
}

const Context = createContext(null);
let serial = 0;
let pending = null;
export const menuPending = () => !!pending;

export function ParameterMenus({ state, send, children, releaseFocus }) {
  const [local, show] = useState(null);
  const ref = useRef(null);
  const open = useCallback((e, actions) => {
    const x = e.clientX, y = e.clientY;
    const fallback = () => show({ ...actions, x, y });
    if (!state.hostMenu || !actions.target || e.shiftKey) return fallback();
    const request = ++serial;
    pending = { request, fallback };
    send("hostMenu", {
      rev: state.rev, request, ...actions.target,
      x: Math.round(x * window.devicePixelRatio), y: Math.round(y * window.devicePixelRatio),
    });
  }, [state.hostMenu, state.rev, send]);

  useEffect(() => {
    const receive = ({ data }) => {
      if (data.type === "park") {
        pending = null;
        show(null);
      } else if (data.type === "menuClosed" && data.request === pending?.request) {
        const { fallback } = pending;
        pending = null;
        if (!data.shown) fallback();
        else releaseFocus();
      }
    };
    window.chrome.webview.addEventListener("message", receive);
    return () => {
      pending = null;
      window.chrome.webview.removeEventListener("message", receive);
    };
  }, [releaseFocus]);

  useLayoutEffect(() => {
    if (!local) return;
    const el = ref.current;
    el.style.left = Math.max(4, Math.min(local.x, innerWidth - el.offsetWidth - 6)) + "px";
    el.style.top = Math.max(4, Math.min(local.y, innerHeight - el.offsetHeight - 6)) + "px";
    el.querySelector('[role="menuitem"]')?.focus({ preventScroll: true });
    const outside = (e) => { if (!el.contains(e.target)) show(null); };
    const close = () => show(null);
    document.addEventListener("pointerdown", outside, true);
    window.addEventListener("resize", close);
    window.addEventListener("blur", close);
    return () => {
      document.removeEventListener("pointerdown", outside, true);
      window.removeEventListener("resize", close);
      window.removeEventListener("blur", close);
    };
  }, [local]);
  const choose = (fn) => {
    show(null);
    fn?.();
    releaseFocus();
  };
  return (
    <Context.Provider value={open}>
      {children}
      {local && (
        <div ref={ref} className="kr-local-menu" onKeyDown={(e) => {
          if (e.key === "Escape" || e.key === "Tab") choose();
        }}>
          <MenuList>
            <MenuItem icon={<ArrowResetRegular />} onClick={() => choose(local.reset)}>
              {t(local.rebind ? "Restore preset value" : "Reset to default")}
            </MenuItem>
            {local.rebind && <MenuItem icon={<ArrowSwapRegular />} onClick={() => choose(local.rebind)}>
              {t("Change parameter slot…")}
            </MenuItem>}
            <MenuItem icon={<AddRegular />} onClick={() => choose(local.link)}>
              {t("Add modulation")}
            </MenuItem>
          </MenuList>
        </div>
      )}
    </Context.Provider>
  );
}

export function useParamActions(actions) {
  const open = useContext(Context);
  return {
    onContextMenuCapture(e) {
      e.preventDefault();
      e.stopPropagation();
      open(e, actions);
    },
    onPointerDownCapture(e) {
      if (e.button === 1) e.preventDefault();
    },
    onAuxClick(e) {
      if (e.button !== 1) return;
      e.preventDefault();
      actions.link();
    },
  };
}
