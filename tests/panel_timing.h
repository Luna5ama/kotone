void pumpPanel() {
  MSG msg;
  if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  } else {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
  }
}

// check --hidden --timing [instrument]. Exercise a real destroy/create cycle.
// Change a parameter between opens so last time's pixels can't pass the test.
void timePanel(Plugin p, const clap_window_t &parent) {
  using Clock = std::chrono::steady_clock;
  auto s = obj(p);
  if (s->current->controls.empty())
    throw std::runtime_error("The timing probe needs at least one slider");
  const int slot = s->current->controls.front().slot;
  std::cout << "open,show_ms,paint_ms,environment_ms,controller_ms,ready_ms,"
               "frame_ms\n";
  for (int run = 0; run < 6; ++run) {
    s->current->values[slot] = run % 2;
    auto start = Clock::now();
    auto elapsed = [&] {
      return std::chrono::duration<double, std::milli>(Clock::now() - start)
          .count();
    };
    require(gui.create(p, parent.api, false) && gui.set_parent(p, &parent) &&
            gui.show(p));
    double show = elapsed();
    UpdateWindow(s->pane);
    double paint = elapsed(), env = -1, controller = -1, ready = -1;
    auto panel = s->panel;
    bool painted = false;
    EventRegistrationToken token{};
    while (!painted) {
      if (FAILED(panel->failure))
        throw std::runtime_error("WebView2 startup failed, HRESULT " +
                                 std::to_string(panel->failure));
      if (elapsed() > 30000)
        throw std::runtime_error(
            !panel->controller ? "Controller creation timed out"
            : !panel->ready    ? "Page startup timed out"
                               : "Updated slider frame timed out");
      if (env < 0 && panel->env)
        env = elapsed();
      if (controller < 0 && panel->controller)
        controller = elapsed();
      if (ready < 0 && panel->ready) {
        ready = elapsed();
        auto handler = Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [&](auto, ICoreWebView2WebMessageReceivedEventArgs *e) -> HRESULT {
              LPWSTR text = nullptr;
              if (SUCCEEDED(e->TryGetWebMessageAsString(&text))) {
                painted = !wcscmp(text, L"painted");
                CoTaskMemFree(text);
              }
              return S_OK;
            });
        require(SUCCEEDED(
            panel->web->add_WebMessageReceived(handler.Get(), &token)));
        auto script = std::wstring(LR"((function frame() {
          const slider = document.querySelector('[data-control] input[type=range]');
          if (!slider || !slider.offsetWidth || +slider.value !== +slider.max * )") +
                      std::to_wstring(run % 2) +
                      LR"() return requestAnimationFrame(frame);
          requestAnimationFrame(() => requestAnimationFrame(() =>
            chrome.webview.postMessage('painted')));
        })())";
        require(SUCCEEDED(panel->web->ExecuteScript(script.c_str(), nullptr)));
      }
      pumpPanel();
    }
    std::cout << run << ',' << show << ',' << paint << ',' << env << ','
              << controller << ',' << ready << ',' << elapsed() << std::endl;
    panel->web->remove_WebMessageReceived(token);
    gui.destroy(p);
    panel.reset();
    auto until = Clock::now() + std::chrono::milliseconds(700);
    while (Clock::now() < until)
      pumpPanel();
  }
}

// check --hidden --lifecycle. Hosts may dispose of the parent HWND before
// releasing the plug-in view. Use a different parent for each attachment.
void checkPanelLifecycle(Plugin a, clap_window_t frame) {
  auto open = [&](Plugin p, bool wait = true) {
    auto parent = frame;
    parent.win32 = CreateWindowW(
        L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 760,
        600, (HWND)frame.win32, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(gui.create(p, parent.api, false) && gui.set_parent(p, &parent) &&
            gui.show(p));
    auto panel = obj(p)->panel;
    auto deadline = GetTickCount64() + 15000;
    while (wait && !panel->mounted) {
      require(!panel->failure && GetTickCount64() < deadline);
      pumpPanel();
    }
    DestroyWindow((HWND)parent.win32);
    gui.destroy(p);
    assert(!obj(p)->pane && !panel->pane);
    assert(bool(panel->parking) == wait);
    return panel;
  };
  auto make = [&] {
    auto p = factory.create_plugin(&factory, obj(a)->host, Descriptor.id);
    require(p && p->init(p));
    return p;
  };
  for (int i = 0; i < 10; ++i)
    assert(!open(a, false)->controller);
  auto b = make(), c = make();
  auto first = open(a);
  auto second = open(b);
  assert(first->web && second->web && first->web.Get() != second->web.Get());
  assert(open(a) == first);
  auto third = open(c);
  assert(!second->parking && !second->web && first->web && third->web);
  SendMessageW(first->parking, WM_TIMER, 1, 0);
  assert(!first->parking && !first->web);
  b->destroy(b);
  c->destroy(c);
  assert(!third->parking && !third->web);
  assert(open(a) != first);
  std::cout
      << "Early close, parent destruction, reuse, eviction and expiry passed\n";
}
