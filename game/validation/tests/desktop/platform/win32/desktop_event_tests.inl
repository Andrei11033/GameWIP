/// @file desktop_event_tests.inl
/// @brief Window event-queue and dispatch validation cases.

/// ------------------------------------------------------------
/// Synthetic event-queue contracts
/// ------------------------------------------------------------

#if DESKTOP_INTERNAL_TEST_HOOKS
void testFixedEventQueue(TestSupport::Context &context)
{
    // Verify queue ownership and event coalescing.
    std::array<Desktop::Types::Event, 3> storage;
    Desktop::Window window;
    if(!context.expectTrue("portable queue hook opens", Desktop::Internal::TestHooks::openPortable(window, storage).ok()))
    {
        return;
    }
    static_cast<void>(
        context.expectEq("hook queue reports external storage", Desktop::Types::Events::StorageKind::External, window.eventQueueInfo().storage));
    static_cast<void>(context.expectEq("native open rejects existing hook state", ErrorCode::AlreadyOpen, window.open({}).status().code()));

    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::ClientPositionChanged{{1, 2}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::ClientPositionChanged{{3, 4}}));
    static_cast<void>(context.expectEq("compatible movement coalesces", std::size_t{1}, window.eventQueueInfo().pendingEvents));

    // Coalesce alternating geometry and redraw notifications without crossing lifecycle events.
    std::array<Desktop::Types::Event, 8> burstStorage;
    Desktop::Window burstWindow;
    if(!context.expectTrue("burst queue hook opens", Desktop::Internal::TestHooks::openPortable(burstWindow, burstStorage).ok()))
    {
        return;
    }

    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::InteractiveMoveResizeStarted{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::ClientPositionChanged{{1, 2}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::ClientPositionChanged{{3, 4}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::ClientPositionChanged{{5, 6}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(burstWindow, Desktop::Types::Events::InteractiveMoveResizeEnded{}));
    static_cast<void>(
        context.expectEq("interleaved geometry and redraw events coalesce", std::size_t{4}, burstWindow.eventQueueInfo().pendingEvents));

    Desktop::Types::Event burstStart;
    Desktop::Types::Event burstPosition;
    Desktop::Types::Event burstRedraw;
    Desktop::Types::Event burstEnd;
    static_cast<void>(context.expectTrue("move start remains first", burstWindow.popEvent(burstStart)));
    static_cast<void>(
        context.expectTrue("move start payload remains first", burstStart.getIf<Desktop::Types::Events::InteractiveMoveResizeStarted>() != nullptr));
    static_cast<void>(context.expectTrue("coalesced position pops", burstWindow.popEvent(burstPosition)));
    static_cast<void>(context.expectTrue("coalesced redraw pops", burstWindow.popEvent(burstRedraw)));
    static_cast<void>(context.expectTrue("move end remains last", burstWindow.popEvent(burstEnd)));
    static_cast<void>(
        context.expectTrue("move end payload remains last", burstEnd.getIf<Desktop::Types::Events::InteractiveMoveResizeEnded>() != nullptr));
    const auto *burstMoved = burstPosition.getIf<Desktop::Types::Events::ClientPositionChanged>();
    static_cast<void>(context.expectTrue("coalesced position keeps its payload type", burstMoved != nullptr));
    if(burstMoved != nullptr)
    {
        static_cast<void>(context.expectEq("coalesced position keeps latest value", Desktop::Types::ScreenPosition{5, 6}, burstMoved->position));
    }
    static_cast<void>(
        context.expectTrue("coalesced redraw keeps its payload type", burstRedraw.getIf<Desktop::Types::Events::RedrawRequested>() != nullptr));
    static_cast<void>(context.expectTrue(
        "coalescing preserves earliest slots and sequences",
        burstStart.sequence == 1 && burstPosition.sequence == 2 && burstRedraw.sequence == 3 && burstEnd.sequence == 4));
    static_cast<void>(context.expectTrue("burst queue closes", burstWindow.close().ok()));

    // A durable event prevents redraws on either side from coalescing together.
    std::array<Desktop::Types::Event, 8> barrierStorage;
    Desktop::Window barrierWindow;
    if(!context.expectTrue("redraw barrier queue opens", Desktop::Internal::TestHooks::openPortable(barrierWindow, barrierStorage).ok()))
    {
        return;
    }
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(barrierWindow, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(barrierWindow, Desktop::Types::Events::FocusChanged{true}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(barrierWindow, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(barrierWindow, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(context.expectEq("redraw coalescing stops at a durable event", std::size_t{3}, barrierWindow.eventQueueInfo().pendingEvents));
    Desktop::Types::Event redrawBeforeFocus;
    Desktop::Types::Event focusBarrier;
    Desktop::Types::Event redrawAfterFocus;
    static_cast<void>(context.expectTrue("pre-barrier redraw remains", barrierWindow.popEvent(redrawBeforeFocus)));
    static_cast<void>(context.expectTrue("focus barrier remains", barrierWindow.popEvent(focusBarrier)));
    static_cast<void>(context.expectTrue("post-barrier redraw remains", barrierWindow.popEvent(redrawAfterFocus)));
    static_cast<void>(context.expectTrue(
        "redraws remain on their respective sides of the barrier",
        redrawBeforeFocus.getIf<Desktop::Types::Events::RedrawRequested>() != nullptr &&
            focusBarrier.getIf<Desktop::Types::Events::FocusChanged>() != nullptr &&
            redrawAfterFocus.getIf<Desktop::Types::Events::RedrawRequested>() != nullptr));
    static_cast<void>(context.expectTrue("redraw barrier queue closes", barrierWindow.close().ok()));

    window.clearEvents();
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(
        window,
        Desktop::Types::Events::ContentScaleChanged{{1.0F, 1.0F}, {1.25F, 1.25F}, {96.0F, 96.0F}, {120.0F, 120.0F}, {1000, 750}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(
        window,
        Desktop::Types::Events::ContentScaleChanged{{1.25F, 1.25F}, {1.5F, 1.5F}, {120.0F, 120.0F}, {144.0F, 144.0F}, {1200, 900}}));
    static_cast<void>(context.expectEq("scale transitions coalesce", std::size_t{1}, window.eventQueueInfo().pendingEvents));
    Desktop::Types::Event scaleEvent;
    static_cast<void>(context.expectTrue("coalesced scale event pops", window.popEvent(scaleEvent)));
    const auto *scale = scaleEvent.getIf<Desktop::Types::Events::ContentScaleChanged>();
    static_cast<void>(context.expectTrue("coalesced scale event has scale payload", scale != nullptr));

    if(scale != nullptr)
    {
        static_cast<void>(
            context.expectEq("coalesced scale keeps earliest predecessor", Desktop::Types::ContentScale{1.0F, 1.0F}, scale->previousScale));
        static_cast<void>(context.expectEq("coalesced scale keeps latest result", Desktop::Types::ContentScale{1.5F, 1.5F}, scale->scale));
        static_cast<void>(context.expectEq("coalesced DPI keeps earliest predecessor", Desktop::Types::Dpi{96.0F, 96.0F}, scale->previousDpi));
        static_cast<void>(context.expectEq("coalesced DPI keeps latest result", Desktop::Types::Dpi{144.0F, 144.0F}, scale->dpi));
        static_cast<void>(context.expectEq("coalesced scale keeps latest pixels", Desktop::Types::PixelSize{1200, 900}, scale->framebufferSize));
    }

    static_cast<void>(Desktop::Internal::TestHooks::enqueue(
        window,
        Desktop::Types::Events::ContentScaleChanged{{1.0F, 1.0F}, {1.25F, 1.25F}, {96.0F, 96.0F}, {120.0F, 120.0F}, {1000, 750}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(
        window,
        Desktop::Types::Events::ContentScaleChanged{{1.25F, 1.25F}, {1.0F, 1.0F}, {120.0F, 120.0F}, {96.0F, 96.0F}, {800, 600}}));
    static_cast<void>(context.expectEq("net-zero scale transition is removed", std::size_t{0}, window.eventQueueInfo().pendingEvents));
    static_cast<void>(context.expectEq("net-zero scale transition is not dropped", std::uint64_t{0}, window.eventQueueInfo().droppedEvents));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::ClientPositionChanged{{1, 2}}));

    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::FocusChanged{true}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::ClientPositionChanged{{5, 6}}));
    static_cast<void>(context.expectEq("noncoalescible event is a barrier", std::size_t{3}, window.eventQueueInfo().pendingEvents));

    // Preserve ordering and account for dropped events.
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(context.expectEq("full queue evicts oldest coalescible event", std::uint64_t{1}, window.eventQueueInfo().droppedEvents));

    Desktop::Types::Event first;
    Desktop::Types::Event second;
    Desktop::Types::Event third;
    static_cast<void>(context.expectTrue("first retained event pops", window.popEvent(first)));
    static_cast<void>(context.expectTrue("focus barrier remains", first.getIf<Desktop::Types::Events::FocusChanged>() != nullptr));
    static_cast<void>(context.expectTrue("second retained event pops", window.popEvent(second)));
    const auto *moved = second.getIf<Desktop::Types::Events::ClientPositionChanged>();
    static_cast<void>(context.expectTrue("post-barrier movement remains", moved != nullptr));

    if(moved != nullptr)
    {
        static_cast<void>(context.expectEq("coalesced movement keeps latest payload", Desktop::Types::ScreenPosition{5, 6}, moved->position));
    }
    static_cast<void>(context.expectTrue("third retained event pops", window.popEvent(third)));
    static_cast<void>(context.expectTrue("redraw event remains queued", third.getIf<Desktop::Types::Events::RedrawRequested>() != nullptr));
    static_cast<void>(context.expectTrue("retained sequences are increasing", first.sequence < second.sequence && second.sequence < third.sequence));

    // Eviction shifts queued events across the end of borrowed ring storage.
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::FocusChanged{true}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::ClientPositionChanged{{7, 8}}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::FocusChanged{false}));
    static_cast<void>(window.popEvent(first));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::RedrawRequested{}));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(window, Desktop::Types::Events::FocusChanged{true}));
    static_cast<void>(context.expectTrue("wrapped queue retains its first durable event", window.popEvent(first)));
    static_cast<void>(context.expectTrue("wrapped queue retains its redraw", window.popEvent(second)));
    static_cast<void>(context.expectTrue("wrapped queue appends its new durable event", window.popEvent(third)));
    static_cast<void>(context.expectTrue(
        "wrapped eviction preserves FIFO and sequences",
        first.getIf<Desktop::Types::Events::FocusChanged>() != nullptr && second.getIf<Desktop::Types::Events::RedrawRequested>() != nullptr &&
            third.getIf<Desktop::Types::Events::FocusChanged>() != nullptr && first.sequence < second.sequence && second.sequence < third.sequence));
    static_cast<void>(context.expectTrue(
        "wrapped pops clear borrowed slots",
        std::ranges::all_of(
            storage,
            [](const Desktop::Types::Event &stored)
            {
                return stored.sequence == 0;
            })));

    // Release borrowed payload storage on pop and close.
    window.clearDroppedEventCount();
    static_cast<void>(context.expectEq("drop count clears", std::uint64_t{0}, window.eventQueueInfo().droppedEvents));
    static_cast<void>(context.expectTrue("hook queue closes", window.close().ok()));

    std::array<Desktop::Types::Event, 1> payloadStorage;
    Desktop::Window payloadWindow;
    if(!context.expectTrue("payload queue hook opens", Desktop::Internal::TestHooks::openPortable(payloadWindow, payloadStorage).ok()))
    {
        return;
    }
    Desktop::Types::Events::FilesDropped dropped;
    dropped.paths.emplace_back("retained-until-close.txt");
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(payloadWindow, std::move(dropped)));
    Desktop::Types::Event removedPayload;
    static_cast<void>(payloadWindow.popEvent(removedPayload));
    static_cast<void>(context.expectEq("pop clears the vacated borrowed event slot", std::uint64_t{0}, payloadStorage[0].sequence));
    static_cast<void>(Desktop::Internal::TestHooks::enqueue(payloadWindow, Desktop::Types::Events::FilesDropped{}));
    static_cast<void>(payloadWindow.close());
    static_cast<void>(context.expectTrue(
        "close releases payloads from borrowed event slots",
        payloadStorage[0].getIf<Desktop::Types::Events::FilesDropped>() == nullptr));
}

void testStickyClose(TestSupport::Context &context)
{
    std::array<Desktop::Types::Event, 4> storage;
    Desktop::Window source;
    if(!context.expectTrue("sticky-close queue hook opens", Desktop::Internal::TestHooks::openPortable(source, storage).ok()))
    {
        return;
    }
    static_cast<void>(Desktop::Internal::TestHooks::requestClose(source, Desktop::Types::Events::CloseRequestSource::User));
    static_cast<void>(Desktop::Internal::TestHooks::requestClose(source, Desktop::Types::Events::CloseRequestSource::System));
    static_cast<void>(context.expectTrue("close request is sticky", source.hasCloseRequest()));
    static_cast<void>(context.expectEq("repeated close request emits once", std::size_t{1}, source.eventQueueInfo().pendingEvents));

    Desktop::Types::Event event;
    static_cast<void>(context.expectTrue("queue remains readable", source.popEvent(event)));
    const auto *close = event.getIf<Desktop::Types::Events::CloseRequested>();
    static_cast<void>(context.expectTrue("typed close payload remains", close != nullptr));

    if(close != nullptr)
    {
        static_cast<void>(context.expectEq("first close source wins", Desktop::Types::Events::CloseRequestSource::User, close->source));
    }
    static_cast<void>(source.close());
}

#endif

/// ------------------------------------------------------------
/// Native event translation
/// ------------------------------------------------------------

void testNativeEventTranslation(TestSupport::Context &context)
{
    // Open a hidden Window and capture native event dispatch.
    Desktop::Types::Description description;
    description.title = "Window native event validation";
    description.windowed.clientSize = {260, 170};
    description.activation.visible = false;
    description.fileDropEnabled = true;

    Desktop::Window window;
    static_cast<void>(context.expectTrue("native event fixture opens", window.open(description, Desktop::Events::owned(64)).ok()));

    if(!window.isOpen())
    {
        return;
    }

    const auto handle = Desktop::Native::Win32::getHandle(window);

    if(!context.expectTrue("native event fixture exposes HWND", handle.ok() && handle.value().window != nullptr))
    {
        static_cast<void>(window.close());
        return;
    }

    // Translate size and fullscreen changes.
    window.clearEvents();
    static_cast<void>(window.setClientSize({300, 210}));
    static_cast<void>(context.expectTrue(
        "native resize translates to ClientSizeChangedEvent",
        consumeEventOfType<Desktop::Types::Events::ClientSizeChanged>(window)));

    window.clearEvents();
    static_cast<void>(window.setWindowMode(Desktop::Types::WindowModes::borderlessFullscreen(window.currentMonitor())));
    static_cast<void>(context.expectTrue(
        "fullscreen transition translates to WindowModeChangedEvent",
        consumeEventOfType<Desktop::Types::Events::WindowModeChanged>(window)));
#if DESKTOP_INTERNAL_TEST_HOOKS
    window.clearEvents();
    static_cast<void>(context.expectTrue(
        "synthetic monitor removal recovery succeeds",
        Desktop::Internal::TestHooks::simulateFullscreenMonitorRemoval(window).ok()));
    static_cast<void>(context.expectEq("monitor removal recovers Windowed mode", Desktop::Types::WindowMode::Windowed, window.windowMode()));
    static_cast<void>(context.expectFalse("monitor removal clears fullscreen monitor", window.fullscreenState().monitor.has_value()));
    Desktop::Types::Event recoveryEvent;
    static_cast<void>(context.expectTrue("recovery queues display event first", window.popEvent(recoveryEvent)));
    static_cast<void>(context.expectTrue(
        "first recovery event is display configuration",
        recoveryEvent.getIf<Desktop::Types::Events::DisplayConfigurationChanged>() != nullptr));
    static_cast<void>(context.expectTrue("recovery queues mode event second", window.popEvent(recoveryEvent)));
    static_cast<void>(
        context.expectTrue("second recovery event is mode change", recoveryEvent.getIf<Desktop::Types::Events::WindowModeChanged>() != nullptr));
    window.clearEvents();
    static_cast<void>(window.setWindowMode(Desktop::Types::WindowModes::borderlessFullscreen(window.currentMonitor())));
#endif
    window.clearEvents();
    static_cast<void>(window.setWindowMode(Desktop::Types::WindowModes::windowed()));
    static_cast<void>(context.expectTrue(
        "windowed restoration translates to WindowModeChangedEvent",
        consumeEventOfType<Desktop::Types::Events::WindowModeChanged>(window)));

    // Translate visibility changes.
    static_cast<void>(SendMessageW(handle.value().window, WM_SHOWWINDOW, FALSE, 0));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_SHOWWINDOW, TRUE, 0));
    static_cast<void>(context.expectTrue("WM_SHOWWINDOW updates visibility cache", window.visible()));
    static_cast<void>(context.expectTrue(
        "WM_SHOWWINDOW translates to VisibilityChangedEvent",
        consumeEventOfType<Desktop::Types::Events::VisibilityChanged>(window)));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_SHOWWINDOW, FALSE, 0));
    static_cast<void>(context.expectFalse("synthetic hide restores visibility cache", window.visible()));
    static_cast<void>(consumeEventOfType<Desktop::Types::Events::VisibilityChanged>(window));

    // Translate presentation and focus changes.
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_SIZE, SIZE_MINIMIZED, MAKELPARAM(300, 210)));
    static_cast<void>(context.expectTrue("WM_SIZE minimize updates presentation cache", window.minimized()));
    static_cast<void>(context.expectTrue(
        "WM_SIZE translates to PresentationStateChangedEvent",
        consumeEventOfType<Desktop::Types::Events::PresentationStateChanged>(window)));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(300, 210)));
    static_cast<void>(context.expectFalse("synthetic restore resets minimized cache", window.minimized()));
    static_cast<void>(consumeEventOfType<Desktop::Types::Events::PresentationStateChanged>(window));

    static_cast<void>(SendMessageW(handle.value().window, WM_KILLFOCUS, 0, 0));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_SETFOCUS, 0, 0));
    static_cast<void>(context.expectTrue("WM_SETFOCUS updates cache", window.focused()));
    static_cast<void>(
        context.expectTrue("WM_SETFOCUS translates to FocusChangedEvent", consumeEventOfType<Desktop::Types::Events::FocusChanged>(window)));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_KILLFOCUS, 0, 0));
    static_cast<void>(context.expectFalse("WM_KILLFOCUS updates cache", window.focused()));
    static_cast<void>(
        context.expectTrue("WM_KILLFOCUS translates to FocusChangedEvent", consumeEventOfType<Desktop::Types::Events::FocusChanged>(window)));

    // Translate pointer and display changes.
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_MOUSEMOVE, 0, MAKELPARAM(2, 2)));
    static_cast<void>(context.expectTrue("WM_MOUSEMOVE updates cursor-presence cache", window.cursorInside()));
    static_cast<void>(context.expectTrue(
        "WM_MOUSEMOVE translates to CursorPresenceChangedEvent",
        consumeEventOfType<Desktop::Types::Events::CursorPresenceChanged>(window)));
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_MOUSELEAVE, 0, 0));
    static_cast<void>(context.expectFalse("WM_MOUSELEAVE updates cursor-presence cache", window.cursorInside()));
    static_cast<void>(context.expectTrue(
        "WM_MOUSELEAVE translates to CursorPresenceChangedEvent",
        consumeEventOfType<Desktop::Types::Events::CursorPresenceChanged>(window)));

    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_DISPLAYCHANGE, 32, MAKELPARAM(1920, 1080)));
    static_cast<void>(context.expectTrue(
        "WM_DISPLAYCHANGE translates to DisplayConfigurationChangedEvent",
        consumeEventOfType<Desktop::Types::Events::DisplayConfigurationChanged>(window)));

    // Translate file drops and redraw requests.
    window.clearEvents();
    const std::wstring droppedPath = L"C:/GameWIP/window-drop-test.txt";
    const std::size_t dropBytes = sizeof(DROPFILES) + (droppedPath.size() + 2) * sizeof(wchar_t);
    HGLOBAL dropMemory = GlobalAlloc(GHND, dropBytes);
    static_cast<void>(context.expectTrue("synthetic drop payload allocates", dropMemory != nullptr));

    if(dropMemory != nullptr)
    {
        auto *drop = static_cast<DROPFILES *>(GlobalLock(dropMemory));
        static_cast<void>(context.expectTrue("synthetic drop payload locks", drop != nullptr));

        if(drop != nullptr)
        {
            drop->pFiles = sizeof(DROPFILES);
            drop->pt = {4, 6};
            drop->fNC = FALSE;
            drop->fWide = TRUE;
            // GlobalAlloc owns dropBytes and the payload intentionally models DROPFILES' variable trailing array.
#if defined(__clang__)
#pragma clang unsafe_buffer_usage begin
#endif
            auto *path = reinterpret_cast<wchar_t *>(reinterpret_cast<std::byte *>(drop) + sizeof(DROPFILES));
            std::copy(droppedPath.begin(), droppedPath.end(), path);
            path[droppedPath.size()] = wchar_t{};
            path[droppedPath.size() + 1] = wchar_t{};
#if defined(__clang__)
#pragma clang unsafe_buffer_usage end
#endif
            static_cast<void>(GlobalUnlock(dropMemory));
            static_cast<void>(SendMessageW(handle.value().window, WM_DROPFILES, reinterpret_cast<WPARAM>(dropMemory), 0));
            dropMemory = nullptr;
            static_cast<void>(
                context.expectTrue("WM_DROPFILES translates to FilesDroppedEvent", consumeEventOfType<Desktop::Types::Events::FilesDropped>(window)));
        }

        if(dropMemory != nullptr)
        {
            static_cast<void>(GlobalFree(dropMemory));
        }
    }

    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_PAINT, 0, 0));
    static_cast<void>(
        context.expectTrue("WM_PAINT translates to RedrawRequestedEvent", consumeEventOfType<Desktop::Types::Events::RedrawRequested>(window)));

    // Translate close intent and release the fixture.
    window.clearEvents();
    static_cast<void>(SendMessageW(handle.value().window, WM_CLOSE, 0, 0));
    static_cast<void>(context.expectTrue("WM_CLOSE sets sticky close intent", window.hasCloseRequest()));
    static_cast<void>(
        context.expectTrue("WM_CLOSE translates to CloseRequestedEvent", consumeEventOfType<Desktop::Types::Events::CloseRequested>(window)));
    static_cast<void>(window.clearCloseRequest());
    static_cast<void>(context.expectTrue("native event fixture closes", window.close().ok()));
}
