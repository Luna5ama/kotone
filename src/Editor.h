// The panel is a page drawn with Fluent UI React, see src/editor. Kotone.vst3
// embeds it and shows it through WebView2. The two sides exchange JSON only.

// In 96 DPI units.
constexpr int MinWidth = 440, MinHeight = 360;
constexpr wchar_t Origin[] = L"https://kotone.invalid/";
constexpr UINT WM_INBOX = WM_APP + 1;
constexpr UINT WM_START_PANEL = WM_APP + 2;

std::wstring wide(const std::string &s) {
  int n =
      MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring out(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
  return out;
}
std::string utf8(const std::wstring &s) {
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0,
                              nullptr, nullptr);
  std::string out(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n,
                      nullptr, nullptr);
  return out;
}

// Windows theme unless the user picked one in the panel. Stored per user, so
// the window has the right color before the page is up.
constexpr Text Themes[] = {"system", "light", "dark"};
DWORD readDword(const wchar_t *key, const wchar_t *name, DWORD value) {
  DWORD size = sizeof value;
  RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value,
               &size);
  return value;
}
int theme() {
  return int(std::min(readDword(L"Software\\Kotone", L"Theme", 0), DWORD(2)));
}
bool darkPanel() {
  int chosen = theme();
  if (chosen)
    return chosen == 2;
  return !readDword(
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", 1);
}

struct Panel : std::enable_shared_from_this<Panel> {
  template <class T> using Com = Microsoft::WRL::ComPtr<T>;
  // No callback or dialog may touch the instrument while pane is null.
  Instrument *s;
  HWND pane;
  HWND parking = nullptr;
  static inline thread_local std::array<Panel *, 2> idle{};
  Com<ICoreWebView2Environment> env;
  Com<ICoreWebView2Controller> controller;
  Com<ICoreWebView2> web;
  HRESULT failure = S_OK;
  std::deque<Json> inbox;
  bool ready = false, mounted = false, dark = darkPanel();
  bool comInitialized = false;
  unsigned shown = 0, ticks = 0, session = 1;
  std::array<double, Num * 2> sent{};
  rack::Values sentRack{};
  float sentTempo = 0, sentRate = 0;
  bool showingMenu = false;
  HWND hostFocus = nullptr;

  Panel(Instrument *owner, HWND h) : s(owner), pane(h) {}

  template <class Handler, class F> auto callback(F f) {
    return Microsoft::WRL::Callback<Handler>(
        [self = shared_from_this(), f](auto, auto value) -> HRESULT {
          try {
            if (self->pane || self->parking)
              f(value);
          } catch (...) {
          }
          return S_OK;
        });
  }

  void fail(HRESULT hr) {
    failure = hr;
    InvalidateRect(pane, nullptr, TRUE);
  }
  void start() {
    failure = S_OK;
    ready = mounted = false;
    if (!comInitialized)
      comInitialized =
          SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    // WebView2 can still call back after the host has dropped this plug-in.
    HMODULE pinned;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_PIN,
                       (LPCWSTR)&__ImageBase, &pinned);
    PWSTR local = nullptr;
    auto hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local);
    if (FAILED(hr))
      return fail(hr);
    // One profile cannot serve hosts with and without administrator rights.
    auto data = fs::path(local) / L"Kotone" /
                (IsUserAnAdmin() ? L"WebView2-Admin" : L"WebView2");
    CoTaskMemFree(local);
    hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data.c_str(), nullptr,
        Microsoft::WRL::Callback<
            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [self = shared_from_this()](
                HRESULT code, ICoreWebView2Environment *made) -> HRESULT {
              if (!self->pane)
                return S_OK;
              if (SUCCEEDED(code)) {
                self->env = made;
                code = self->createController();
              }
              if (FAILED(code))
                self->fail(code);
              return S_OK;
            })
            .Get());
    if (FAILED(hr))
      fail(hr);
  }
  HRESULT createController() {
    return env->CreateCoreWebView2Controller(
        pane,
        Microsoft::WRL::Callback<
            ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [self = shared_from_this()](
                HRESULT code, ICoreWebView2Controller *made) -> HRESULT {
              if (!self->pane) {
                if (made)
                  made->Close();
              } else if (FAILED(code))
                self->fail(code);
              else
                self->attach(made);
              return S_OK;
            })
            .Get());
  }
  void attach(ICoreWebView2Controller *made) {
    controller = made;
    controller->put_IsVisible(IsWindowVisible(pane));
    controller->get_CoreWebView2(&web);
    Com<ICoreWebView2Settings> settings;
    web->get_Settings(&settings);
    settings->put_AreDefaultContextMenusEnabled(FALSE);
    settings->put_AreDevToolsEnabled(FALSE);
    settings->put_IsStatusBarEnabled(FALSE);
    settings->put_IsZoomControlEnabled(FALSE);
    Com<ICoreWebView2Settings3> keys;
    if (SUCCEEDED(settings.As(&keys)))
      keys->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    Com<ICoreWebView2Settings5> pinch;
    if (SUCCEEDED(settings.As(&pinch)))
      pinch->put_IsPinchZoomEnabled(FALSE);
    applyTheme();

    EventRegistrationToken token;
    web->AddWebResourceRequestedFilter(L"https://kotone.invalid/*",
                                       COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    web->add_WebResourceRequested(
        callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [this](ICoreWebView2WebResourceRequestedEventArgs *e) {
              servePage(e);
            })
            .Get(),
        &token);
    web->add_NavigationStarting(
        callback<ICoreWebView2NavigationStartingEventHandler>(
            [](ICoreWebView2NavigationStartingEventArgs *e) {
              LPWSTR uri = nullptr;
              if (SUCCEEDED(e->get_Uri(&uri)) && uri && wcscmp(uri, Origin))
                e->put_Cancel(TRUE);
              CoTaskMemFree(uri);
            })
            .Get(),
        &token);
    web->add_NewWindowRequested(
        callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2NewWindowRequestedEventArgs *e) {
              e->put_Handled(TRUE);
            })
            .Get(),
        &token);
    web->add_WebMessageReceived(
        callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2WebMessageReceivedEventArgs *e) {
              receive(e);
            })
            .Get(),
        &token);
    web->add_ProcessFailed(
        callback<ICoreWebView2ProcessFailedEventHandler>(
            [this](ICoreWebView2ProcessFailedEventArgs *e) {
              COREWEBVIEW2_PROCESS_FAILED_KIND kind;
              if (FAILED(e->get_ProcessFailedKind(&kind)))
                return;
              if (kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED &&
                  kind != COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED)
                return;
              ready = mounted = false;
              if (!pane)
                return; // Discard a failed parked view on the next open.
              if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)
                web->Reload();
              else
                post({{"type", "restart"}});
            })
            .Get(),
        &token);
    layout();
    web->Navigate(Origin);
  }
  void servePage(ICoreWebView2WebResourceRequestedEventArgs *e) {
    auto module = (HMODULE)&__ImageBase;
    auto found = FindResourceW(module, L"EDITOR", (LPCWSTR)RT_RCDATA);
    require(found != nullptr);
    Com<IStream> body;
    body.Attach(SHCreateMemStream(
        (const BYTE *)LockResource(LoadResource(module, found)),
        SizeofResource(module, found)));
    Com<ICoreWebView2WebResourceResponse> page;
    if (SUCCEEDED(env->CreateWebResourceResponse(
            body.Get(), 200, L"OK",
            L"Content-Type: text/html; charset=utf-8\r\n"
            L"Cache-Control: no-store\r\n"
            L"Content-Security-Policy: default-src 'none'; "
            L"script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
            L"img-src data:; font-src data:",
            &page)))
      e->put_Response(page.Get());
  }
  void applyTheme() {
    dark = darkPanel();
    auto color = background();
    Com<ICoreWebView2Controller2> two;
    if (controller && SUCCEEDED(controller.As(&two)))
      two->put_DefaultBackgroundColor(
          {BYTE(mounted ? 255 : 0), GetRValue(color), GetGValue(color),
           GetBValue(color)});
    InvalidateRect(pane, nullptr, TRUE);
  }
  // Match the first WebView frame (editor/theme.js).
  COLORREF background() const {
    return dark ? RGB(24, 24, 23) : RGB(241, 240, 236);
  }
  void layout() {
    RECT r;
    GetClientRect(pane, &r);
    if (controller)
      controller->put_Bounds(r);
  }

  // Dialogs and restarts must not run inside a WebView2 callback.
  void post(Json msg) {
    inbox.push_back(std::move(msg));
    PostMessageW(pane, WM_INBOX, 0, 0);
  }
  void receive(ICoreWebView2WebMessageReceivedEventArgs *e) {
    if (!pane)
      return;
    LPWSTR text = nullptr;
    if (FAILED(e->get_WebMessageAsJson(&text)))
      return;
    auto msg = Json::parse(utf8(text), nullptr, false);
    CoTaskMemFree(text);
    if (!msg.is_object())
      return;
    auto type = msg.value("type", "");
    if (type != "ready" && msg.value("session", 0u) != session)
      return;
    msg.erase("path");
    if (type != "load")
      return post(std::move(msg));
    Com<ICoreWebView2WebMessageReceivedEventArgs2> args;
    Com<ICoreWebView2ObjectCollectionView> objects;
    Com<IUnknown> first;
    Com<ICoreWebView2File> file;
    LPWSTR path = nullptr;
    if (SUCCEEDED(e->QueryInterface(IID_PPV_ARGS(&args))) &&
        SUCCEEDED(args->get_AdditionalObjects(&objects)) && objects &&
        SUCCEEDED(objects->GetValueAtIndex(0, &first)) &&
        SUCCEEDED(first.As(&file)) && SUCCEEDED(file->get_Path(&path))) {
      msg["path"] = utf8(path);
      CoTaskMemFree(path);
    }
    post(std::move(msg));
  }
  void send(const Json &msg) {
    if (web && ready)
      web->PostWebMessageAsJson(
          wide(msg.dump(-1, ' ', false, Json::error_handler_t::replace))
              .c_str());
  }
  // Only indices into this native snapshot can be selected by the page.
  std::vector<fs::path> banks;
  void sendLibrary() {
    banks.clear();
    auto root = folder() / L"Instruments";
    std::ifstream file(root / L"library.json", std::ios::binary);
    auto catalog = file ? Json::parse(file, nullptr, false) : Json();
    Json items = Json::array();
    std::error_code ec;
    fs::recursive_directory_iterator it(
        root, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      if (it.depth() >= 1)
        it.disable_recursion_pending();
      auto path = it->path();
      auto attrs = GetFileAttributesW(path.c_str());
      if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
        it.disable_recursion_pending();
        continue;
      }
      if ((attrs & FILE_ATTRIBUTE_DIRECTORY) ||
          _wcsicmp(path.extension().c_str(), L".kotone"))
        continue;
      auto filename = utf8(path.filename().wstring());
      auto category = it.depth() ? utf8(path.parent_path().filename().wstring()) : "Other";
      Json item = {{"index", banks.size()}, {"file", filename},
                   {"category", category}, {"name", utf8(path.stem().wstring())},
                   {"active", s->source == path}};
      if (catalog.contains(filename)) {
        auto &meta = catalog.at(filename);
        if (meta.contains("name") && meta["name"].is_string())
          item["name"] = meta["name"];
        if (meta.contains("presets") && meta["presets"].is_number_unsigned())
          item["count"] = meta["presets"];
      }
      banks.push_back(path);
      items.push_back(std::move(item));
    }
    send({{"type", "library"}, {"items", items}, {"folder", utf8(root.wstring())}});
  }

  const clap_host_context_menu_t *hostMenu() const {
    auto menu = (const clap_host_context_menu_t *)s->host->get_extension(
        s->host, CLAP_EXT_CONTEXT_MENU);
    return menu && menu->can_popup && menu->popup && menu->can_popup(s->host)
               ? menu
               : nullptr;
  }
  void popup(const Json &m) {
    int index;
    if (m.contains("param")) {
      int i = rack::paramIndex(m.at("param"));
      require(i >= 0);
      index = Num + i;
    } else {
      index = m.at("slot");
      require(index >= 0 && index < Num);
    }
    if (showingMenu)
      return;
    auto opened = session;
    auto menu = hostMenu();
    bool shown = false;
    if (menu) {
      RECT rect{};
      GetClientRect(pane, &rect);
      int x = std::clamp(m.at("x").get<int>(), 0, int(rect.right));
      int y = std::clamp(m.at("y").get<int>(), 0, int(rect.bottom));
      clap_context_menu_target_t target{CLAP_CONTEXT_MENU_TARGET_KIND_PARAM,
                                        Base + unsigned(index)};
      // The host may run a nested message loop and destroy the editor here.
      showingMenu = true;
      shown = menu->popup(s->host, &target, 0, x, y);
      showingMenu = false;
    }
    if (pane && opened == session)
      send({{"type", "menuClosed"}, {"shown", shown}, {"request", m.at("request")}});
  }
  void sendState() {
    if (!ready)
      return;
    auto &rt = *s->current;
    Json presets = Json::array(), controls = Json::array(),
         slots = Json::array(), values = Json::object();
    for (auto &p : rt.pack["presets"])
      presets.push_back(p["name"]);
    // null is free, an empty name belongs to a control of another instrument.
    for (auto &b : rt.bindings)
      slots.push_back(b.empty() ? Json() : Json(""));
    auto &chosen = rt.pack["presets"][rt.preset]["values"];
    for (auto &c : rt.controls) {
      controls.push_back({{"id", c.id},
                          {"identity", c.identity},
                          {"name", c.name},
                          {"description", c.description},
                          {"unit", c.unit},
                          {"low", c.low},
                          {"high", c.high},
                          {"log", c.log},
                          {"steps", c.steps},
                          {"slot", c.slot},
                          {"default", c.normalize(chosen[c.id])}});
      if (c.slot < Num)
        slots[c.slot] = c.name;
      sent[c.slot] = rt.values[c.slot];
      values[std::to_string(c.slot)] = sent[c.slot];
    }
    lastLive = nullptr;
    lastStep = -1;
    shown = s->rev;
    rack::Settings::Read settings(rt.rack.settings);
    for (int i = 0; i < rack::Count; ++i)
      sentRack[i] = settings.ptr->params->get(i);
    sentTempo = rt.rack.tempo.load(std::memory_order_relaxed);
    sentRate = s->rate;
    send({{"type", "state"},
          {"session", session},
          {"rev", s->rev},
          {"version", KOTONE_VERSION},
          {"theme", Themes[theme()]},
          {"dark", dark},
          {"name", rt.pack["name"]},
          {"source", s->origin},
          {"path", utf8(s->source.wstring())},
          {"error", s->error},
          {"preset", rt.preset},
          {"presets", presets},
          {"rack", rt.rack.settings.save()},
          {"schema", rack::describe()},
          {"rate", sentRate},
          {"tempo", sentTempo},
          {"hostMenu", hostMenu() != nullptr},
          {"controls", controls},
          {"slots", slots},
          {"values", values}});
  }
  int lastStep = -1;
  Json lastLive;
  void sendValues() {
    auto &rt = *s->current;
    auto frame = s->monitor.read(s->rate);
    if (!frame.is_null())
      send(frame);
    int step = rt.rack.cursor.load(std::memory_order_relaxed);
    rack::Settings::Read settings(rt.rack.settings);
    Json params;
    for (int i = 0; i < rack::Count; ++i) {
      auto x = settings.ptr->params->get(i);
      if (x != sentRack[i])
        params[rack::defs[i].id] = sentRack[i] = x;
    }
    float bpm = rt.rack.tempo.load(std::memory_order_relaxed);
    if (!params.empty() || sentTempo != bpm || sentRate != s->rate) {
      sentTempo = bpm;
      sentRate = s->rate;
      send({{"type", "rackValues"}, {"rev", s->rev}, {"params", params},
            {"tempo", sentTempo}, {"rate", sentRate}});
    }
    Json live;
    for (auto &route : settings.ptr->routes) {
      int i = route.to;
      auto id = i < rack::Count ? rack::defs[i].id : "@" + rt.controls[i - rack::Count].identity;
      live[id] = rt.rack.live[i].load(std::memory_order_relaxed);
    }
    if (step != lastStep || live != lastLive) {
      lastLive = live;
      send({{"type", "cursor"}, {"rev", s->rev}, {"step", lastStep = step}, {"live", live}});
    }
    Json values; // Allocate an object only when something actually changed.
    for (auto &c : rt.controls) {
      double v = rt.values[c.slot];
      if (v != sent[c.slot])
        values[std::to_string(c.slot)] = sent[c.slot] = v;
    }
    if (!values.empty())
      send({{"type", "values"}, {"rev", s->rev}, {"values", values}});
  }

  // Runs on the host's UI thread. The page keeps animating in its own process
  // while an instrument compiles.
  void handle(const Json &m) {
    auto type = m.at("type").get<std::string>();
    if (type == "ready") {
      ready = true;
      sendState();
    } else if (type == "mounted") {
      mounted = true;
      applyTheme();
    } else if (type == "restart") {
      controller.Reset();
      web.Reset();
      start();
    } else if (type == "fit") {
      // The host gave no scale and shows the panel on a differently scaled
      // monitor than the one its size was based on.
      s->rescale(GetDpiForWindow(pane) / 96.);
      auto ext = (const clap_host_gui_t *)s->host->get_extension(s->host,
                                                                 CLAP_EXT_GUI);
      if (ext)
        ext->request_resize(s->host, s->width, s->height);
    } else if (type == "release") {
      auto focus = GetFocus();
      if (!showingMenu && focus && (focus == pane || IsChild(pane, focus)))
        SetFocus(IsWindow(hostFocus) ? hostFocus : GetParent(pane));
    } else if (type == "dismiss") {
      s->error = nullptr;
    } else if (type == "theme") {
      auto at =
          std::find(std::begin(Themes), std::end(Themes), m.at("value"));
      require(at != std::end(Themes));
      DWORD value = DWORD(at - Themes);
      RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Kotone", L"Theme",
                      REG_DWORD, &value, sizeof value);
      applyTheme();
      sendState();
    } else if (type == "library") {
      sendLibrary();
    } else if (type == "selectBank") {
      s->load(banks.at(m.at("index").get<size_t>()));
      sendState();
    } else if (type == "load") {
      s->load(wide(m.at("path")));
      sendState();
    } else if (type == "open") {
      auto path = ask(false);
      if (!path.empty()) {
        s->load(path);
        sendState();
      }
    } else if (type == "export") {
      auto path = ask(true);
      if (path.empty())
        return;
      auto file = utf8(path.wstring());
      auto bytes = s->current->single().encode();
      std::ofstream dest(path, std::ios::binary);
      dest << bytes;
      dest.close();
      if (dest.good())
        send({{"type", "exported"}, {"file", file}});
      else {
        s->error = {{"action", "export"}, {"file", file}};
        sendState();
      }
    } else if (m.at("rev") != s->rev) {
      // Aimed at a sound that has been replaced meanwhile.
      sendState();
    } else if (type == "hostMenu") {
      popup(m);
    } else if (type == "rackParams") {
      auto &patch = m.at("params");
      require(patch.is_object() && patch.size() <= rack::Count);
      std::vector<std::pair<int, float>> edits;
      for (auto &[id, value] : patch.items()) {
        int i = rack::paramIndex(id);
        require(i >= 0);
        auto &d = rack::defs[i];
        float x = value;
        require(x >= d.low && x <= d.high && (!d.stepped() || std::round(x) == x));
        edits.emplace_back(i, x);
      }
      rack::Settings::Read read(s->current->rack.settings);
      for (auto [i, x] : edits) {
        sentRack[i] = x;
        if (read.ptr->params->set(i, x))
          s->markEdited(Num + i);
      }
      s->requestFlush();
    } else if (type == "rack" || type == "rackEdit") {
      auto &rt = *s->current;
      if (type == "rackEdit") {
        rt.rack.settings.edit(m.at("patch"), rt.controls);
      } else {
        rt.rack.settings.publish(m.at("rack"), rt.controls);
        auto params = (const clap_host_params_t *)s->host->get_extension(s->host, CLAP_EXT_PARAMS);
        if (params && params->rescan)
          params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
      }
      auto ext = (const clap_host_state_t *)s->host->get_extension(s->host, CLAP_EXT_STATE);
      if (ext && ext->mark_dirty)
        ext->mark_dirty(s->host);
    } else if (type == "set") {
      int slot = m.at("slot");
      require(slot >= 0 && slot < Num * 2);
      double v = std::clamp(m.at("value").get<double>(), 0., 1.);
      s->current->values[slot] = sent[slot] = v;
      if (slot < Num) {
        s->markEdited(slot);
        s->requestFlush();
      }
    } else if (type == "preset" || type == "rebind") {
      try {
        if (type == "preset")
          s->change(s->current->bank(), m.at("index"));
        else
          s->rebind(m.at("index"), m.at("slot"));
        s->error = nullptr;
      } catch (const std::exception &e) {
        s->error = {{"action", type}, {"detail", e.what()}};
      }
      sendState();
    }
  }
  fs::path ask(bool save) {
    wchar_t file[32768]{};
    OPENFILENAMEW dlg{};
    dlg.lStructSize = sizeof dlg;
    dlg.hwndOwner = pane;
    dlg.lpstrFile = file;
    dlg.nMaxFile = DWORD(std::size(file));
    dlg.lpstrFilter = L"Kotone (*.kotone)\0*.kotone\0\0";
    dlg.lpstrDefExt = L"kotone";
    dlg.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    auto opened = session;
    auto done = save ? GetSaveFileNameW(&dlg) : GetOpenFileNameW(&dlg);
    // The host may have closed the panel while the dialog was up.
    return done && pane && opened == session ? fs::path(file) : fs::path();
  }
  void drain() {
    while (pane && !inbox.empty()) {
      auto msg = std::move(inbox.front());
      inbox.pop_front();
      try {
        handle(msg);
      } catch (const std::exception &) {
        // Malformed messages change nothing.
      }
    }
  }
  void tick() {
    if (!ready || !IsWindowVisible(pane))
      return;
    auto focus = GetFocus();
    if (focus && focus != pane && !IsChild(pane, focus))
      hostFocus = focus;
    if (++ticks % 6 == 0) {
      bool news = s->follow();
      // Windows, or the panel of another instance, may change the theme.
      if (dark != darkPanel()) {
        applyTheme();
        news = true;
      }
      if (news)
        sendState();
    }
    if (shown != s->rev)
      sendState();
    else
      sendValues();
  }
  // The VST3 wrapper destroys its child window on every editor close. Move
  // the controller before Windows destroys the children, even when the host
  // destroys its own frame first. Keep two pages for switching between tracks
  // on the same UI thread. Never transfer one between instruments.
  static LRESULT CALLBACK idleProc(HWND h, UINT m, WPARAM w, LPARAM l,
                                   UINT_PTR, DWORD_PTR ref) {
    if (m == WM_TIMER && w == 1) {
      auto panel = reinterpret_cast<Panel *>(ref);
      if (panel->parking == h)
        panel->close();
      return 0;
    }
    return DefSubclassProc(h, m, w, l);
  }
  void park() {
    if (!mounted || !ready || !controller || failure)
      return;
    auto h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC",
                             nullptr, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!h)
      return;
    if (!SetWindowSubclass(h, idleProc, 1, DWORD_PTR(this)) ||
        !SetTimer(h, 1, 120000, nullptr) ||
        FAILED(controller->put_IsVisible(FALSE)) ||
        FAILED(controller->put_ParentWindow(h))) {
      DestroyWindow(h);
      return;
    }
    pane = nullptr;
    inbox.clear();
    hostFocus = nullptr;
    ++session;
    send({{"type", "park"}});
    if (idle[1])
      idle[1]->close();
    parking = h;
    idle[1] = idle[0];
    idle[0] = this;
  }
  void unpark() {
    if (parking) {
      if (idle[0] == this)
        idle[0] = idle[1];
      idle[1] = nullptr;
      DestroyWindow(parking);
      parking = nullptr;
    }
  }
  bool resume(HWND h) {
    if (!parking)
      return false;
    if (!ready || FAILED(controller->put_ParentWindow(h))) {
      close();
      return false;
    }
    unpark();
    pane = h;
    ticks = 0;
    layout();
    applyTheme();
    sendState();
    return true;
  }
  void close() {
    pane = nullptr;
    ready = false;
    inbox.clear();
    if (controller)
      controller->Close();
    controller.Reset();
    web.Reset();
    env.Reset();
    unpark();
    if (comInitialized) {
      comInitialized = false;
      CoUninitialize();
    }
  }

  // The instrument and current preset are already available, even on the
  // very first open. Show them until React has mounted its controls.
  void startup(HDC dc, bool zh) {
    auto dpi = GetDpiForWindow(pane);
    auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    RECT r;
    GetClientRect(pane, &r);
    r.left = px(20);
    r.right -= px(20);
    SetBkMode(dc, TRANSPARENT);
    auto line = [&](const std::wstring &text, int y, int size, int weight,
                    COLORREF color) {
      auto font = CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0,
                              DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                              L"Segoe UI");
      auto old = SelectObject(dc, font);
      SetTextColor(dc, color);
      r.top = px(y);
      DrawTextW(dc, text.c_str(), -1, &r,
                DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
      SelectObject(dc, old);
      DeleteObject(font);
    };
    auto &rt = *s->current;
    auto fg = dark ? RGB(255, 255, 255) : RGB(36, 36, 36);
    auto secondary = dark ? RGB(214, 214, 214) : RGB(97, 97, 97);
    line(wide(rt.pack["name"]), 16, 20, FW_SEMIBOLD, fg);
    line(wide(rt.pack["presets"][rt.preset]["name"]), 44, 12, FW_NORMAL,
         secondary);
    line(zh ? L"正在加载控件…" : L"Loading controls…", 78, 14, FW_NORMAL,
         secondary);
  }
  void paint() {
    PAINTSTRUCT ps;
    auto dc = BeginPaint(pane, &ps);
    bool zh = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    if (failure) {
      bool absent = failure == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
      wchar_t text[512];
      if (absent)
        wcscpy_s(text, zh ? L"Kotone 的界面需要 Microsoft Edge WebView2 "
                            L"Runtime。\n点击打开下载页面，安装后重新打开此窗口。"
                          : L"Kotone's panel needs the Microsoft Edge WebView2 "
                            L"Runtime.\nClick to open the download page, then "
                            L"reopen this window.");
      else
        swprintf_s(text,
                   zh ? L"界面启动失败 (0x%08X)。\n点击重试。"
                      : L"The panel failed to start (0x%08X).\nClick to retry.",
                   unsigned(failure));
      UINT dpi = GetDpiForWindow(pane);
      auto font = CreateFontW(-MulDiv(14, dpi, 96), 0, 0, 0, 400, 0, 0, 0,
                              DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                              zh ? L"Microsoft YaHei UI" : L"Segoe UI");
      auto old = SelectObject(dc, font);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, dark ? RGB(255, 255, 255) : RGB(36, 36, 36));
      RECT r, box;
      GetClientRect(pane, &r);
      InflateRect(&r, -MulDiv(24, dpi, 96), 0);
      box = r;
      DrawTextW(dc, text, -1, &box, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
      r.top = std::max(0L, (r.bottom - (box.bottom - box.top)) / 2);
      DrawTextW(dc, text, -1, &r, DT_CENTER | DT_WORDBREAK);
      SelectObject(dc, old);
      DeleteObject(font);
    } else if (!mounted)
      startup(dc, zh);
    EndPaint(pane, &ps);
  }
  void click() {
    if (failure == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
      ShellExecuteW(pane, L"open",
                    L"https://go.microsoft.com/fwlink/p/?LinkId=2124703",
                    nullptr, nullptr, SW_SHOWNORMAL);
    else if (failure) {
      InvalidateRect(pane, nullptr, TRUE);
      start();
    }
  }
};

LRESULT CALLBACK paneProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR,
                          DWORD_PTR ref) {
  auto s = (Instrument *)ref;
  // Keep the panel alive through messages that close it.
  auto panel = s->panel;
  if (panel && panel->pane == h)
    switch (m) {
    case WM_ERASEBKGND: {
      RECT r;
      GetClientRect(h, &r);
      SetDCBrushColor((HDC)w, panel->background());
      FillRect((HDC)w, &r, (HBRUSH)GetStockObject(DC_BRUSH));
      return 1;
    }
    case WM_PAINT:
      panel->paint();
      return 0;
    case WM_SIZE:
      panel->layout();
      InvalidateRect(h, nullptr, TRUE);
      return 0;
    case WM_SHOWWINDOW:
      s->monitor.visible.store(w != 0, std::memory_order_relaxed);
      if (w)
        SetTimer(h, 1, 33, nullptr);
      else
        KillTimer(h, 1);
      if (panel->controller)
        panel->controller->put_IsVisible(w != 0);
      break;
    case WM_START_PANEL:
      UpdateWindow(h);
      if (panel->pane)
        panel->start();
      return 0;
    case WM_TIMER:
      panel->tick();
      return 0;
    case WM_INBOX:
      panel->drain();
      return 0;
    case WM_LBUTTONUP:
      panel->click();
      return 0;
    case WM_DESTROY:
      s->monitor.visible.store(false, std::memory_order_relaxed);
      panel->park();
      break;
    }
  if (m == WM_NCDESTROY && s->pane == h) {
    s->pane = nullptr;
    RemoveWindowSubclass(h, paneProc, 1);
    if (panel && !panel->parking) {
      panel->close();
      s->panel.reset();
    }
  }
  return DefSubclassProc(h, m, w, l);
}

bool supports(Plugin, const char *api, bool floating) {
  return api && !floating && !std::strcmp(api, CLAP_WINDOW_API_WIN32);
}
bool adjust(Plugin p, uint32_t *w, uint32_t *h) {
  auto scale = obj(p)->scale;
  *w = std::max(*w, uint32_t(MinWidth * scale));
  *h = std::max(*h, uint32_t(MinHeight * scale));
  return true;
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
      if (auto pane = obj(p)->pane)
        DestroyWindow(pane);
    },
    [](Plugin p, double scale) {
      if (!(scale >= .5 && scale <= 8))
        return false;
      obj(p)->rescale(scale);
      obj(p)->hostScale = true;
      return true;
    },
    [](Plugin p, uint32_t *w, uint32_t *h) {
      *w = obj(p)->width;
      *h = obj(p)->height;
      return true;
    },
    [](Plugin) { return true; },
    [](Plugin, clap_gui_resize_hints_t *hints) {
      *hints = {true, true, false, 1, 1};
      return true;
    },
    adjust,
    [](Plugin p, uint32_t w, uint32_t h) {
      auto s = obj(p);
      s->width = int(w);
      s->height = int(h);
      return !s->pane || SetWindowPos(s->pane, nullptr, 0, 0, int(w), int(h),
                                      SWP_NOZORDER | SWP_NOACTIVATE);
    },
    [](Plugin p, const clap_window_t *parent) {
      if (!parent || !supports(p, parent->api, false) || !parent->win32)
        return false;
      auto s = obj(p);
      if (s->pane)
        return false;
      HWND h = CreateWindowExW(
          0, L"STATIC", L"Kotone", WS_CHILD | WS_CLIPCHILDREN | SS_NOTIFY, 0, 0,
          s->width, s->height, (HWND)parent->win32, nullptr,
          GetModuleHandleW(nullptr), nullptr);
      if (!h)
        return false;
      s->pane = h;
      if (!SetWindowSubclass(h, paneProc, 1, (DWORD_PTR)s)) {
        s->pane = nullptr;
        DestroyWindow(h);
        return false;
      }
      if (!s->panel || !s->panel->resume(h)) {
        s->panel = std::make_shared<Panel>(s, h);
        PostMessageW(h, WM_START_PANEL, 0, 0);
      }
      if (!s->hostScale && GetDpiForWindow(h) != std::lround(s->scale * 96))
        s->panel->post({{"type", "fit"}});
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
