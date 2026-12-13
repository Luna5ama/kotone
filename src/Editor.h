constexpr int W = 640, H = 450;
void choose(Instrument *s, bool save) {
  wchar_t file[2048]{};
  OPENFILENAMEW dlg{};
  dlg.lStructSize = sizeof dlg;
  dlg.hwndOwner = s->pane;
  dlg.lpstrFile = file;
  dlg.nMaxFile = 2048;
  dlg.lpstrFilter = L"Kotone instrument\0*.kotone\0\0";
  dlg.lpstrDefExt = L"kotone";
  dlg.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_EXPLORER |
              (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  if (save) {
    if (!GetSaveFileNameW(&dlg))
      return;
    auto bytes = s->current->single().dump();
    std::ofstream dest(file, std::ios::binary);
    dest << bytes;
    dest.close();
    require(dest.good());
    s->status = "Exported";
  } else if (GetOpenFileNameW(&dlg))
    s->open(file);
}
void paint(Instrument *s, HDC dc) {
  auto &rt = *s->current;
  constexpr auto bg = RGB(20, 24, 32), card = RGB(43, 51, 65),
                 fg = RGB(240, 243, 248), muted = RGB(164, 179, 199),
                 accent = RGB(115, 232, 199);
  auto rect = [&](int x, int y, int w, int h, COLORREF c) {
    RECT r{x, y, x + w, y + h};
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
  };
  auto text = [&](int x, int y, int w, std::string str, int size, COLORREF c) {
    wchar_t buf[1024]{};
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, buf, 1024);
    HFONT f =
        CreateFontW(-size, 0, 0, 0, size > 18 ? 600 : 400, 0, 0, 0,
                    DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    auto old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    RECT r{x, y, x + w, y + size + 9};
    DrawTextW(dc, buf, -1, &r, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    DeleteObject(f);
  };
  rect(0, 0, W, H, bg);
  text(24, 15, 200, "K O T O N E", 16, accent);
  text(24, 44, 340, rt.pack.at("name"), 29, fg);
  for (int i = 0; i < 2; i++) {
    rect(382 + i * 120, 21, 112, 36, i ? card : accent);
    text(400 + i * 120, 29, 90, i ? "Export" : "Load", 16, i ? fg : bg);
  }
  rect(24, 91, 590, 38, card);
  text(40, 99, 460, rt.pack["presets"][rt.preset]["name"], 17, fg);
  text(513, 97, 100, "<        >", 20, accent);
  for (int row = 0; row < 4; row++) {
    int i = s->page * 4 + row;
    if (i >= rt.controls.size())
      break;
    auto &c = rt.controls[i];
    int y = 144 + row * 65;
    double v = rt.values[c.slot];
    char buf[96];
    snprintf(buf, sizeof buf, "K%03d    %s", c.slot + 1, c.name.c_str());
    if (c.slot >= Num)
      snprintf(buf, sizeof buf, "Local    %s", c.name.c_str());
    text(24, y, 270, buf, 16, fg);
    snprintf(buf, sizeof buf, "%.2f %s", c.real(v), c.unit.c_str());
    text(483, y, 132, buf, 16, accent);
    rect(25, y + 24, 588, 5, card);
    rect(25, y + 24, int(v * 588), 5, accent);
    rect(23 + int(v * 588), y + 20, 4, 13, fg);
    text(24, y + 34, 590, c.description, 14, muted);
  }
  text(24, 414, 460, s->status, 14, muted);
  text(493, 411, 128, "<   Page " + std::to_string(s->page + 1) + "   >", 16,
       accent);
}
LRESULT CALLBACK panelProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR,
                           DWORD_PTR ref) {
  auto s = (Instrument *)ref;
  int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
  try {
    if (m == WM_ERASEBKGND)
      return 1;
    if (m == WM_PAINT) {
      PAINTSTRUCT ps;
      auto dc = BeginPaint(h, &ps);
      auto tmp = CreateCompatibleDC(dc);
      auto bmp = CreateCompatibleBitmap(dc, W, H);
      auto old = SelectObject(tmp, bmp);
      paint(s, tmp);
      BitBlt(dc, 0, 0, W, H, tmp, 0, 0, SRCCOPY);
      SelectObject(tmp, old);
      DeleteObject(bmp);
      DeleteDC(tmp);
      EndPaint(h, &ps);
      return 0;
    }
    if (m == WM_TIMER) {
      InvalidateRect(h, nullptr, FALSE);
      if (!s->source.empty()) {
        std::error_code err;
        auto t = fs::last_write_time(s->source, err);
        if (!err && t != s->stamp) {
          s->stamp = t;
          s->open(s->source, true);
        }
      }
      return 0;
    }
    if (m == WM_LBUTTONUP || m == WM_CAPTURECHANGED) {
      s->drag = -1;
      if (GetCapture() == h)
        ReleaseCapture();
      return 0;
    }
    auto &rt = *s->current;
    if (m == WM_DROPFILES) {
      wchar_t path[32768]{};
      DragQueryFileW((HDROP)w, 0, path, 32768);
      DragFinish((HDROP)w);
      s->open(path);
      return 0;
    }
    if (m == WM_RBUTTONUP && y >= 144 && y < 404) {
      int index = s->page * 4 + (y - 144) / 65;
      if (index >= rt.controls.size())
        return 0;
      HMENU menu = CreatePopupMenu();
      for (int group = 0; group < 8; group++) {
        HMENU sub = CreatePopupMenu();
        char label[130];
        snprintf(label, sizeof label, "K%03d - K%03d", group * 16 + 1,
                 group * 16 + 16);
        AppendMenuA(menu, MF_POPUP, (UINT_PTR)sub, label);
        for (int i = group * 16; i < group * 16 + 16; i++) {
          Text name = rt.bindings[i].empty() ? "Free" : "Inactive";
          for (auto &c : rt.controls)
            if (c.slot == i)
              name = c.name.c_str();
          snprintf(label, sizeof label, "K%03d  %s", i + 1, name);
          AppendMenuA(sub, MF_STRING, i + 1, label);
        }
      }
      POINT pt{x, y};
      ClientToScreen(h, &pt);
      auto choice =
          TrackPopupMenu(menu, TPM_RETURNCMD, pt.x, pt.y, 0, h, nullptr);
      DestroyMenu(menu);
      if (choice && &rt == s->current.get() &&
          MessageBoxW(h,
                      L"Reassign this control? Existing automation stays on "
                      L"its slot. Occupied bindings will swap.",
                      L"Kotone", MB_OKCANCEL) == IDOK &&
          &rt == s->current.get())
        s->rebind(index, choice - 1);
      return 0;
    }
    if (m == WM_LBUTTONDOWN) {
      if (y >= 21 && y < 57 && x >= 382) {
        choose(s, x >= 502);
        return 0;
      }
      if (y >= 91 && y <= 129) {
        int n = int(rt.pack["presets"].size());
        s->change(rt.pack, (rt.preset + n + (x < 550 ? -1 : 1)) % n);
        return 0;
      }
      if (y >= 405 && x > 480) {
        s->page = std::clamp(s->page + (x < 550 ? -1 : 1), 0,
                             std::max(0, (int(rt.controls.size()) - 1) / 4));
        return 0;
      }
      if (y >= 144 && y < 404 && (y - 144) % 65 < 35) {
        auto i = s->page * 4 + (y - 144) / 65;
        if (i < rt.controls.size()) {
          s->drag = rt.controls[i].slot;
          SetCapture(h);
        }
      }
    }
    if ((m == WM_LBUTTONDOWN || m == WM_MOUSEMOVE) && (w & MK_LBUTTON) &&
        s->drag >= 0) {
      rt.values[s->drag] = std::clamp((x - 25) / 588., 0., 1.);
      if (s->drag < Num)
        s->dirty[s->drag] = true;
      auto ext = (const clap_host_params_t *)s->host->get_extension(
          s->host, CLAP_EXT_PARAMS);
      if (ext && ext->request_flush)
        ext->request_flush(s->host);
      InvalidateRect(h, nullptr, FALSE);
      return 0;
    }
    if (m == WM_NCDESTROY) {
      s->pane = nullptr;
      s->drag = -1;
      RemoveWindowSubclass(h, panelProc, 1);
    }
  } catch (const std::exception &e) {
    s->status = e.what();
    return 0;
  }
  return DefSubclassProc(h, m, w, l);
}
bool supports(Plugin, const char *api, bool floating) {
  return api && !floating && !std::strcmp(api, CLAP_WINDOW_API_WIN32);
}
const clap_plugin_gui_t gui = {
    supports,
    [](Plugin, const char **api, bool *f) {
      *api = CLAP_WINDOW_API_WIN32;
      *f = false;
      return true;
    },
    supports,
    [](Plugin p) {
      auto s = obj(p);
      if (s->pane) {
        DestroyWindow(s->pane);
        s->pane = nullptr;
      }
    },
    [](Plugin, double) { return false; },
    [](Plugin, uint32_t *w, uint32_t *h) {
      *w = W;
      *h = H;
      return true;
    },
    [](Plugin) { return false; },
    [](Plugin, clap_gui_resize_hints_t *) { return false; },
    [](Plugin, uint32_t *w, uint32_t *h) {
      *w = W;
      *h = H;
      return true;
    },
    [](Plugin, uint32_t w, uint32_t h) { return w == W && h == H; },
    [](Plugin p, const clap_window_t *parent) {
      if (!parent || !supports(p, parent->api, false) || !parent->win32)
        return false;
      auto s = obj(p);
      if (s->pane)
        return false;
      HWND h = CreateWindowExW(0, L"STATIC", L"Kotone", WS_CHILD | SS_NOTIFY, 0,
                               0, W, H, (HWND)parent->win32, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
      if (!h)
        return false;
      s->pane = h;
      if (!SetWindowSubclass(h, panelProc, 1, (DWORD_PTR)s)) {
        DestroyWindow(h);
        s->pane = nullptr;
        return false;
      }
      DragAcceptFiles(h, TRUE);
      SetTimer(h, 1, 200, nullptr);
      return true;
    },
    [](Plugin, const clap_window_t *) { return false; },
    [](Plugin, const char *) {},
    [](Plugin p) {
      if (!obj(p)->pane)
        return false;
      ShowWindow(obj(p)->pane, SW_SHOWNA);
      return true;
    },
    [](Plugin p) {
      if (!obj(p)->pane)
        return false;
      ShowWindow(obj(p)->pane, SW_HIDE);
      return true;
    }};
