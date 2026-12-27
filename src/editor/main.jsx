import { memo, useCallback, useEffect, useLayoutEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import {
  Body1Strong,
  Button,
  Caption1,
  Dialog,
  DialogActions,
  DialogBody,
  DialogContent,
  DialogSurface,
  DialogTitle,
  DialogTrigger,
  Dropdown,
  Field,
  FluentProvider,
  Input,
  Menu,
  MenuDivider,
  MenuGroupHeader,
  MenuItemRadio,
  MenuList,
  MenuPopover,
  MenuTrigger,
  MessageBar,
  MessageBarActions,
  MessageBarBody,
  MessageBarTitle,
  MenuGroup,
  Option,
  Slider,
  Spinner,
  Subtitle1,
  Subtitle2,
  Toast,
  ToastTitle,
  Toaster,
  Toolbar,
  ToolbarButton,
  Tooltip,
  makeStyles,
  mergeClasses,
  tokens,
  useId,
  useToastController,
} from "@fluentui/react-components";
import {
  ArrowDownloadRegular,
  ArrowExportRegular,
  ArrowResetRegular,
  AddRegular,
  ChevronLeftRegular,
  ChevronRightRegular,
  DismissRegular,
  FolderOpenRegular,
  LibraryRegular,
  SearchRegular,
  CheckmarkRegular,
  MoreHorizontalRegular,
} from "@fluentui/react-icons";
import { Studio } from "./Rack.jsx";
import { darkTheme, lightTheme } from "./theme.js";
import { ParameterMenus, useParamActions, menuPending } from "./Interaction.jsx";
import { t } from "./text.js";

const Slots = 128;
const bridge = window.chrome.webview;
let session = 0;
const send = (type, data) => bridge.postMessage({ type, session, ...data });
const fileName = (path) => path.split(/[\\/]/).pop();
const slotName = (slot) => "K" + String(slot + 1).padStart(3, "0");
const clamp = (v) => Math.min(1, Math.max(0, v));

const real = (c, v) => (c.log ? c.low * (c.high / c.low) ** v : c.low + (c.high - c.low) * v);
const normal = (c, v) =>
  clamp(c.log ? Math.log(v / c.low) / Math.log(c.high / c.low) : (v - c.low) / (c.high - c.low));

const position = (c, v) => Math.round(v * (c.steps.length - 1));

/** Enough digits for the control's range, without trailing zeros. */
function format(c, v) {
  if (c.steps.length) return c.steps[position(c, v)];
  const value = real(c, v);
  if (c.log) return String(Number(value.toPrecision(4)));
  const digits = Math.max(0, Math.min(6, 3 - Math.floor(Math.log10(c.high - c.low) + 1e-9)));
  return String(Number(value.toFixed(digits)));
}

// The DAW takes typing-keyboard notes and the space bar. Hand focus back after
// each mouse action, except while a text box, menu, list or dialog needs keys.
let focusTimer;
const cancelRelease = () => clearTimeout(focusTimer);
function releaseFocus() {
  cancelRelease();
  const opened = session;
  focusTimer = setTimeout(() => {
    if (!opened || session !== opened || menuPending()) return;
    const typing = document.activeElement?.matches("input:not([type=range]),textarea,select,[contenteditable=true]");
    if (!typing && !document.querySelector('[role=menu],[role=listbox],[role=dialog],[aria-expanded="true"]'))
      send("release");
  }, 300);
}

const useStyles = makeStyles({
  app: {
    height: "100%",
    display: "flex",
    flexDirection: "column",
    backgroundColor: tokens.colorNeutralBackground2,
  },
  libraryRows: { display: "flex", flexDirection: "column", rowGap: "4px", minHeight: 0, overflowY: "auto" },
  libraryItem: { justifyContent: "flex-start", textAlign: "left", minHeight: "54px", flexShrink: 0 },
  title: { flexGrow: 1, minWidth: 0, display: "flex", flexDirection: "column" },
  clip: { overflow: "hidden", textOverflow: "ellipsis", whiteSpace: "nowrap" },
  subtle: { color: tokens.colorNeutralForeground3 },
  dropdown: { flexGrow: 1, minWidth: 0 },
  listbox: { maxHeight: "min(320px, 60vh)" },
  message: { margin: `0 ${tokens.spacingHorizontalXL} ${tokens.spacingVerticalM}`, flexShrink: 0 },
  scroll: {
    flexGrow: 1,
    minHeight: 0,
    overflowY: "auto",
    scrollbarGutter: "stable",
    scrollbarWidth: "thin",
    scrollbarColor: `${tokens.colorNeutralStrokeAccessible} transparent`,
    padding: `2px calc(${tokens.spacingHorizontalXL} - 12px) ${tokens.spacingVerticalXL} ${tokens.spacingHorizontalXL}`,
  },
  grid: {
    display: "grid",
    gridTemplateColumns: "repeat(auto-fit, minmax(min(100%, 340px), 1fr))",
    gap: tokens.spacingHorizontalM,
  },
  card: { display: "flex", flexDirection: "column", minWidth: 0, rowGap: tokens.spacingVerticalXS },
  row: { display: "flex", alignItems: "center", columnGap: tokens.spacingHorizontalS },
  name: { flexGrow: 1, minWidth: 0 },
  value: {
    width: "104px",
    flexShrink: 0,
    "& input": { textAlign: "right", fontVariantNumeric: "tabular-nums", userSelect: "text" },
  },
  slot: { minWidth: "48px", flexShrink: 0, fontVariantNumeric: "tabular-nums" },
  chosen: {
    minHeight: "24px",
    display: "flex",
    alignItems: "center",
    color: tokens.colorBrandForeground1,
  },
  // Each label is centred on its tick, half a thumb in from the card's edge.
  steps: { position: "relative", height: "20px", marginLeft: "4px", marginRight: "4px" },
  step: {
    position: "absolute",
    transform: "translateX(-50%)",
    padding: `0 ${tokens.spacingHorizontalXXS}`,
    border: "none",
    borderRadius: tokens.borderRadiusSmall,
    backgroundColor: "transparent",
    color: tokens.colorNeutralForeground3,
    fontFamily: "inherit",
    fontSize: tokens.fontSizeBase200,
    lineHeight: tokens.lineHeightBase200,
    whiteSpace: "nowrap",
    cursor: "pointer",
    ":hover": { backgroundColor: tokens.colorSubtleBackgroundHover },
  },
  current: { color: tokens.colorBrandForeground1, fontWeight: tokens.fontWeightSemibold },
  // Fluent insets the rail by half a thumb. Line it up with the text.
  slider: { marginLeft: "-6px", marginRight: "-6px" },
  overlay: {
    position: "fixed",
    inset: 0,
    zIndex: 2000000,
    display: "flex",
    flexDirection: "column",
    alignItems: "center",
    justifyContent: "center",
    rowGap: tokens.spacingVerticalM,
    backgroundColor: tokens.colorBackgroundOverlay,
  },
  drop: {
    pointerEvents: "none",
    backgroundColor: tokens.colorNeutralBackground2,
    "::after": {
      content: '""',
      position: "absolute",
      inset: tokens.spacingHorizontalL,
      border: `${tokens.strokeWidthThick} dashed ${tokens.colorBrandStroke1}`,
      borderRadius: tokens.borderRadiusXLarge,
    },
  },
  dropIcon: { fontSize: "48px", color: tokens.colorBrandForeground1 },
  // Short loads finish before the overlay becomes visible.
  busy: {
    backgroundColor: tokens.colorNeutralBackground2,
    animationName: { from: { opacity: 0 }, to: { opacity: 1 } },
    animationDuration: tokens.durationNormal,
    animationDelay: "250ms",
    animationFillMode: "both",
  },
  dialog: { display: "flex", flexDirection: "column", rowGap: tokens.spacingVerticalM },
});

function reason(error) {
  if (error.code === "type") return t("Only .kotone files can be loaded.");
  if (error.code === "missing")
    return t("The file can't be read. Check that it still exists and isn't in use.");
  if (error.code === "other")
    return t("The file now contains a different instrument. Open it again to switch.");
  if (error.detail?.includes("LLVM-C.dll"))
    return t("This older instrument needs LLVM-C.dll next to Kotone.vst3.");
  return t("The file is damaged or isn't a Kotone instrument.");
}

function ErrorBar({ error, onDismiss }) {
  const s = useStyles();
  const name = error.file && fileName(error.file);
  let title = t("That change couldn't be made.");
  let body = error.detail;
  if (error.action === "load") {
    title = t("Couldn't load {0}", name);
    body = `${reason(error)} ${t("The previous sound is still playing.")}`;
  } else if (error.action === "export") {
    title = t("Couldn't export {0}", name);
    body = t("The file couldn't be written.");
  }
  return (
    <MessageBar intent="error" layout="multiline" className={s.message}>
      <MessageBarBody>
        <MessageBarTitle>{title}</MessageBarTitle>
        {body}
      </MessageBarBody>
      <MessageBarActions
        containerAction={
          <Button
            appearance="transparent"
            aria-label={t("Dismiss")}
            icon={<DismissRegular />}
            onClick={onDismiss}
          />
        }
      />
    </MessageBar>
  );
}

function ValueBox({ control, value, label, onChange }) {
  const s = useStyles();
  const [draft, setDraft] = useState(null);
  const commit = () => {
    const v = Number(draft);
    if (draft?.trim() && Number.isFinite(v)) {
      const inside = Math.min(control.high, Math.max(control.low, v));
      onChange(normal(control, inside));
    }
    setDraft(null);
  };
  return (
    <Input
      className={s.value}
      size="small"
      appearance="filled-darker"
      inputMode="decimal"
      aria-label={label}
      value={draft ?? format(control, value)}
      contentAfter={control.unit ? <Caption1 className={s.subtle}>{control.unit}</Caption1> : undefined}
      onFocus={(e) => {
        setDraft(format(control, value));
        const input = e.target;
        requestAnimationFrame(() => input.select());
      }}
      onChange={(_, d) => setDraft(d.value)}
      onBlur={commit}
      onKeyDown={(e) => {
        if (e.key === "Enter") {
          commit();
          e.target.blur();
          releaseFocus();
        } else if (e.key === "Escape") {
          setDraft(null);
          // Let React drop the draft before blur would commit it.
          const input = e.target;
          setTimeout(() => {
            input.blur();
            releaseFocus();
          });
        }
      }}
    />
  );
}

const ControlCard = memo(function ControlCard({ control: c, value, set, rebind, link, modulated }) {
  const s = useStyles();
  const id = useId("control");
  const reset = () => set(c.slot, c.default);
  const last = c.steps.length - 1;
  const local = c.slot >= Slots;
  const add = () => link("@" + c.identity);
  const actions = useParamActions({
    target: local ? null : { slot: c.slot }, reset, link: add, rebind: () => rebind(c),
  });
  return (
    <div className={s.card} data-control={c.id} {...actions}>
      <div className={s.row}>
        <Body1Strong id={id} className={mergeClasses(s.name, s.clip)} title={c.name}>
          {c.name}
        </Body1Strong>
        <Tooltip relationship="label" content={t("Add modulation")}>
          <Button className="kr-card-link" size="small" appearance="subtle" icon={<AddRegular />}
            data-linked={!!modulated} onClick={add} />
        </Tooltip>
        {last > 0 ? (
          <Body1Strong className={s.chosen} data-value>
            {format(c, value)}
          </Body1Strong>
        ) : (
          <ValueBox control={c} value={value} label={c.name} onChange={(v) => set(c.slot, v)} />
        )}
        <Tooltip
          relationship="description"
          content={
            local ? t("Not exposed to the DAW") : t("DAW parameter {0}. Select to change.", slotName(c.slot))
          }
        >
          <Button className={s.slot} data-slot={c.slot} size="small" appearance="subtle" onClick={() => rebind(c)}>
            {local ? t("Local") : slotName(c.slot)}
          </Button>
        </Tooltip>
      </div>
      <Slider
        className={s.slider}
        aria-labelledby={id}
        aria-valuetext={`${format(c, value)} ${c.unit}`.trim()}
        // A fractional step would make Fluent paint a tick for each one.
        max={last > 0 ? last : 1000}
        step={last > 0 ? 1 : undefined}
        value={last > 0 ? position(c, value) : Math.round(value * 1000)}
        onChange={(_, d) => set(c.slot, d.value / (last > 0 ? last : 1000))}
        onDoubleClick={reset}
      />
      {last > 0 && (
        <div className={s.steps}>
          {c.steps.map((name, i) => (
            <button
              key={i}
              type="button"
              tabIndex={-1}
              className={mergeClasses(s.step, i === position(c, value) && s.current)}
              style={{ left: `${(100 * i) / last}%` }}
              onClick={() => set(c.slot, i / last)}
            >
              {name}
            </button>
          ))}
        </div>
      )}
      {modulated && <span className="kr-meter" data-meter={"@" + c.identity} />}
      <Caption1 className={s.subtle}>{c.description}</Caption1>
    </div>
  );
});

function SlotDialog({ control, slots, onClose, onApply }) {
  const s = useStyles();
  const local = control.slot >= Slots;
  const [slot, setSlot] = useState(local ? null : control.slot);
  const label = (i) =>
    `${slotName(i)}  ${slots[i] === null ? t("Free") : slots[i] || t("Kept for another instrument")}`;
  let note = null;
  if (slot !== null && slot !== control.slot && slots[slot] !== null) {
    if (slots[slot])
      note = local
        ? t("{0} will become a local control.", slots[slot])
        : t("{0} will move to {1}.", slots[slot], slotName(control.slot));
    else
      note = local
        ? t("This slot is kept for another instrument. Its binding will be replaced.")
        : t("This slot is kept for another instrument. Its binding will move to {0}.", slotName(control.slot));
  }
  return (
    <Dialog open onOpenChange={(_, d) => !d.open && onClose()}>
      <DialogSurface>
        <DialogBody>
          <DialogTitle>{t("Change parameter slot")}</DialogTitle>
          <DialogContent className={s.dialog}>
            <Field label={control.name}>
              <Dropdown
                aria-label={t("Slot")}
                listbox={{ className: s.listbox }}
                value={slot === null ? "" : label(slot)}
                selectedOptions={slot === null ? [] : [String(slot)]}
                onOptionSelect={(_, d) => setSlot(Number(d.optionValue))}
              >
                {slots.map((_, i) => (
                  <Option key={i} value={String(i)}>
                    {label(i)}
                  </Option>
                ))}
              </Dropdown>
            </Field>
            {note && (
              <MessageBar intent="warning" layout="multiline">
                <MessageBarBody>{note}</MessageBarBody>
              </MessageBar>
            )}
            <Caption1 className={s.subtle}>
              {t("Existing automation stays on its slot and will control whatever is assigned there.")}
            </Caption1>
          </DialogContent>
          <DialogActions>
            <DialogTrigger disableButtonEnhancement>
              <Button>{t("Cancel")}</Button>
            </DialogTrigger>
            <Button
              appearance="primary"
              disabled={slot === null || slot === control.slot}
              onClick={() => onApply(slot)}
            >
              {t("Change")}
            </Button>
          </DialogActions>
        </DialogBody>
      </DialogSurface>
    </Dialog>
  );
}

function useDropTarget(load) {
  const [over, setOver] = useState(false);
  const latest = useRef(load);
  latest.current = load;
  useEffect(() => {
    const files = (e) => e.dataTransfer?.types.includes("Files");
    const drag = (e) => {
      e.preventDefault();
      e.dataTransfer.dropEffect = files(e) ? "copy" : "none";
      setOver(files(e));
    };
    const leave = (e) => e.relatedTarget === null && setOver(false);
    const drop = (e) => {
      e.preventDefault();
      setOver(false);
      if (files(e)) latest.current([...e.dataTransfer.files]);
    };
    const events = { dragenter: drag, dragover: drag, dragleave: leave, drop };
    for (const [name, fn] of Object.entries(events)) window.addEventListener(name, fn);
    return () => {
      for (const [name, fn] of Object.entries(events)) window.removeEventListener(name, fn);
    };
  }, []);
  return over;
}

function Library({ onSelect, onClose }) {
  const s = useStyles();
  const [data, setData] = useState(null);
  const [query, setQuery] = useState("");
  const [category, setCategory] = useState("");
  useEffect(() => {
    const receive = ({ data }) => {
      if (data.type === "library") setData(data);
    };
    bridge.addEventListener("message", receive);
    send("library");
    return () => bridge.removeEventListener("message", receive);
  }, []);
  const items = data?.items ?? [];
  const categories = [...new Set(items.map((i) => i.category))].sort((a, b) => t(a).localeCompare(t(b)));
  const results = items.filter((i) =>
    (!category || i.category === category) &&
    [i.name, i.file, i.category, t(i.category)].join(" ").toLowerCase().includes(query.trim().toLowerCase())
  ).sort((a, b) => a.name.localeCompare(b.name));
  return (
    <Dialog open onOpenChange={(_, d) => !d.open && onClose()}>
      <DialogSurface style={{ padding: 16 }}>
        <DialogBody>
          <DialogTitle action={<Button appearance="subtle" aria-label={t("Close")} icon={<DismissRegular />} onClick={onClose} />}>
            {t("Library")} · {results.length}
          </DialogTitle>
          <DialogContent style={{ display: "flex", flexDirection: "column", gap: 12 }}>
            <div className={s.row}>
              <Input className={s.dropdown} contentBefore={<SearchRegular />} placeholder={t("Search instruments")}
                aria-label={t("Search instruments")} value={query} onChange={(_, d) => setQuery(d.value)} />
              <Dropdown style={{ minWidth: 116, width: "34%" }} listbox={{ className: s.listbox }}
                aria-label={t("Category")} value={t(category || "All")} selectedOptions={[category]}
                onOptionSelect={(_, d) => setCategory(d.optionValue)}>
                {["", ...categories].map((c) => <Option key={c} value={c}>{t(c || "All")}</Option>)}
              </Dropdown>
            </div>
            {!data ? <Spinner /> : !items.length ? (
              <div>{t("Install the Instruments folder next to Kotone.vst3.")}<br /><Caption1>{data.folder}</Caption1></div>
            ) : !results.length ? t("No matching instruments") : (
              <div className={s.libraryRows} key={category + query}>
                {results.map((i) => (
                  <Button key={i.index} className={s.libraryItem} appearance={i.active ? "outline" : "subtle"}
                    title={i.file} aria-current={i.active} onClick={() => onSelect(i)}>
                    <span className={s.title}>
                      <Body1Strong className={s.clip}>{i.name}</Body1Strong>
                      <Caption1 className={s.subtle}>{t(i.category)}{i.count ? " · " + t("{0} presets", i.count) : ""}</Caption1>
                    </span>
                    {i.active && <CheckmarkRegular />}
                  </Button>
                ))}
              </div>
            )}
          </DialogContent>
        </DialogBody>
      </DialogSurface>
    </Dialog>
  );
}

function App({ state, values, error, setError, busy, setBusy, set, exported }) {
  const s = useStyles();
  const [rebinding, setRebinding] = useState(null);
  const toaster = useId("toaster");
  const { dispatchToast } = useToastController(toaster);
  const [library, setLibrary] = useState(false);
  const { rev, preset, presets, controls } = state;

  useLayoutEffect(() => send("mounted"), []);
  useEffect(() => setRebinding(null), [rev, state.session]);
  useEffect(() => {
    if (exported)
      dispatchToast(
        <Toast>
          <ToastTitle>{t("Exported {0}", fileName(exported.file))}</ToastTitle>
        </Toast>,
        { intent: "success" },
      );
  }, [exported, dispatchToast]);

  const over = useDropTarget((files) => {
    const file = files.find((f) => /\.kotone$/i.test(f.name));
    if (!file) {
      setError({ action: "load", code: "type", file: files[0]?.name ?? "" });
      return;
    }
    setError(null);
    setBusy(file.name);
    // The host reads the path from the File object. Pages never see it.
    bridge.postMessageWithAdditionalObjects({ type: "load", session }, [file]);
  });
  const choose = (index) => {
    setBusy(presets[index]);
    send("preset", { rev, index });
  };
  const step = (by) => choose((preset + by + presets.length) % presets.length);
  const restore = () => choose(preset);

  let source = t("Built-in sound. Drop a .kotone file here to replace it.");
  if (state.source === "file") source = t("Following {0}", fileName(state.path));
  if (state.source === "project") source = t("Sound saved in this project");

  return (
    <div className={mergeClasses(s.app, "kr-app")}>
      <div className="kr-mast">
        <header>
          <div className="kr-identity">
            <svg className="kr-mark" viewBox="0 0 36 36" aria-label="Kotone">
              <path d="M4 13V23 M11 6V30 M18 11V25 M25 4L18 13 M25 32L18 23 M32 14V22"
                fill="none" stroke="currentColor" strokeWidth="3.6" strokeLinecap="round" />
            </svg>
            <div className={s.title}>
              <Subtitle1 as="h1" className={s.clip} style={{ margin: 0 }} title={state.name}>
                {state.name}
              </Subtitle1>
              <Caption1 className={mergeClasses(s.subtle, s.clip)} title={state.path || undefined} data-source={state.source}>
                {source}
              </Caption1>
            </div>
          </div>
          <div className="kr-tools">
            <Button appearance="primary" icon={<LibraryRegular />} onClick={() => setLibrary(true)}>
              {t("Library")}
            </Button>
            <Button appearance="subtle" icon={<FolderOpenRegular />} onClick={() => send("open")}>
              {t("Open")}
            </Button>
            <Button appearance="subtle" icon={<ArrowExportRegular />} onClick={() => send("export")}>
              {t("Export")}
            </Button>
            <Menu
              checkedValues={{ theme: [state.theme] }}
              onCheckedValueChange={(_, d) => send("theme", { value: d.checkedItems[0] })}
            >
              <MenuTrigger disableButtonEnhancement>
                <Tooltip content={t("More")} relationship="label">
                  <Button appearance="subtle" icon={<MoreHorizontalRegular />} />
                </Tooltip>
              </MenuTrigger>
              <MenuPopover>
                <MenuList>
                  <MenuGroup>
                    <MenuGroupHeader>{t("Theme")}</MenuGroupHeader>
                    <MenuItemRadio name="theme" value="system">
                      {t("Use system setting")}
                    </MenuItemRadio>
                    <MenuItemRadio name="theme" value="light">
                      {t("Light")}
                    </MenuItemRadio>
                    <MenuItemRadio name="theme" value="dark">
                      {t("Dark")}
                    </MenuItemRadio>
                  </MenuGroup>
                  <MenuDivider />
                  <MenuGroup>
                    <MenuGroupHeader>Kotone {state.version}</MenuGroupHeader>
                  </MenuGroup>
                </MenuList>
              </MenuPopover>
            </Menu>
          </div>
        </header>
        <div className="kr-presets">
          <span className="kr-counter">{String(preset + 1).padStart(2, "0")} / {String(presets.length).padStart(2, "0")}</span>
          <Dropdown
            className={s.dropdown}
            aria-label={t("Preset")}
            listbox={{ className: s.listbox }}
            value={presets[preset]}
            selectedOptions={[String(preset)]}
            onOptionSelect={(_, d) => choose(Number(d.optionValue))}
          >
            {presets.map((name, i) => (
              <Option key={i} value={String(i)}>
                {name}
              </Option>
            ))}
          </Dropdown>
          <Toolbar aria-label={t("Preset")} style={{ padding: 0 }}>
            <Tooltip content={t("Previous preset")} relationship="label">
              <ToolbarButton icon={<ChevronLeftRegular />} disabled={presets.length < 2} onClick={() => step(-1)} />
            </Tooltip>
            <Tooltip content={t("Next preset")} relationship="label">
              <ToolbarButton icon={<ChevronRightRegular />} disabled={presets.length < 2} onClick={() => step(1)} />
            </Tooltip>
            <Tooltip content={t("Restore preset values")} relationship="label">
              <ToolbarButton icon={<ArrowResetRegular />} onClick={restore} />
            </Tooltip>
          </Toolbar>
        </div>
      </div>
      {error && <ErrorBar error={error} onDismiss={() => setError(null)} />}
      <ParameterMenus key={rev} state={state} send={send} releaseFocus={releaseFocus}>
        <Studio state={state} send={send} scroll={s.scroll}>
          {(link, routes) => (
            <div className={s.grid}>
              {controls.map((c) => (
                <ControlCard key={c.id} control={c} value={values[c.slot]} set={set} rebind={setRebinding}
                  link={link} modulated={routes.some((r) => r.to === "@" + c.identity)} />
              ))}
            </div>
          )}
        </Studio>
      </ParameterMenus>
      {library && (
        <Library onClose={() => setLibrary(false)} onSelect={(item) => {
          setLibrary(false);
          setBusy(item.name);
          send("selectBank", { index: item.index });
        }} />
      )}
      {rebinding && (
        <SlotDialog
          control={rebinding}
          slots={state.slots}
          onClose={() => setRebinding(null)}
          onApply={(slot) => {
            send("rebind", { rev, index: controls.indexOf(rebinding), slot });
            setRebinding(null);
          }}
        />
      )}
      {busy && (
        <div className={mergeClasses(s.overlay, s.busy)}>
          <Spinner label={t("Loading {0}", busy)} />
        </div>
      )}
      {over && (
        <div className={mergeClasses(s.overlay, s.drop)} data-drop>
          <ArrowDownloadRegular className={s.dropIcon} />
          <Subtitle2>{t("Drop to load this sound")}</Subtitle2>
        </div>
      )}
      <Toaster toasterId={toaster} position="bottom" />
    </div>
  );
}

function Root() {
  const [state, setState] = useState(null);
  const [values, setValues] = useState({});
  const [error, setError] = useState(null);
  const [busy, setBusy] = useState(null);
  const [exported, setExported] = useState(null);
  const rev = useRef(0);

  const set = useCallback((slot, value) => {
    setValues((old) => ({ ...old, [slot]: value }));
    send("set", { rev: rev.current, slot, value });
  }, []);

  useEffect(() => {
    const receive = ({ data }) => {
      if (data.type === "park") {
        cancelRelease();
        session = 0;
        setBusy(null);
        setExported(null);
        setError(null);
        // Preserve clean cards (and scroll position). An unfinished edit
        // or a popup needs a fresh tree on the next open.
        if (document.activeElement?.matches("input:not([type=range])") ||
            document.querySelector("[role=menu],[role=listbox],[role=dialog],[data-drop]"))
          setState(null);
      } else if (data.type === "state") {
        session = data.session;
        rev.current = data.rev;
        setState((old) => old?.rev === data.rev ? { ...data, controls: old.controls } : data);
        setValues(data.values);
        setError(data.error);
        setBusy(null);
      } else if (data.type === "values" && data.rev === rev.current) {
        setValues((old) => ({ ...old, ...data.values }));
      } else if (data.type === "exported") {
        setExported(data);
      }
    };
    bridge.addEventListener("message", receive);
    document.addEventListener("pointerdown", cancelRelease, true);
    document.addEventListener("pointerup", releaseFocus, true);
    document.addEventListener("keydown", cancelRelease, true);
    document.addEventListener("keyup", (e) => {
      if (e.key === "Escape" || e.key === "Enter") releaseFocus();
    }, true);
    document.addEventListener("contextmenu", (e) => e.preventDefault());
    send("ready");
  }, []);

  const dismiss = (next) => {
    setError(next);
    if (!next) send("dismiss");
  };
  if (!state) return null;
  return (
    <FluentProvider
      theme={state.dark ? darkTheme : lightTheme}
      style={{ height: "100%", colorScheme: state.dark ? "dark" : "light" }}
    >
      <App {...{ state, values, error, setError: dismiss, busy, setBusy, set, exported }} />
    </FluentProvider>
  );
}

createRoot(document.getElementById("root")).render(<Root />);
