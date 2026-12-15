/// @file health_test.inl
/// @brief Logger lifecycle, health, and statistics tests.

void testQueryDefaultsAndLifecycle(TestContext &context)
{
    const ScopedLoggerShutdown shutdown;

    // Compare query defaults before, during, and after initialization.
    const Logger::Types::LogFilePathResult beforeInitPath = Logger::getLogFilePath();
    context.expectEq("log path before init reports NotOpen", beforeInitPath.status().code(), GameWIP::Status::Types::Code::NotOpen);
    context.expectEq("output before init is disabled", Logger::getOutput(), Logger::Types::OutputMode::None);
    context.expectEq("queue limits before init are empty", Logger::getQueueLimits().softQueueSize, std::size_t{0});
    context.expectEq("health before init is disabled", Logger::getHealth().state, Logger::Types::Health::State::Disabled);

    expectStarted(context, "query lifecycle console init", Logger::init(makeConsoleConfig()));
    context.expectEq("output while active is console", Logger::getOutput(), Logger::Types::OutputMode::Console);
    const Logger::Types::LogFilePathResult consolePath = Logger::getLogFilePath();
    context.expectEq("log path without file output reports NotOpen", consolePath.status().code(), GameWIP::Status::Types::Code::NotOpen);

    static_cast<void>(Logger::shutdown());
    const Logger::Types::LogFilePathResult afterShutdownPath = Logger::getLogFilePath();
    context.expectEq("log path after shutdown reports NotOpen", afterShutdownPath.status().code(), GameWIP::Status::Types::Code::NotOpen);
    context.expectEq("output after shutdown is disabled", Logger::getOutput(), Logger::Types::OutputMode::None);
}

void testShutdownAndHealthEpoch(TestContext &context)
{
    const ScopedLoggerShutdown shutdown;
    OwnedLoggerConfig config = makeFileConfig(context, "health-epoch");
    expectStarted(context, "health epoch init", Logger::init(config.ready()));

#if LOGGER_INTERNAL_TEST_HOOKS
    // Observe health snapshots across an injected worker failure.
    std::atomic<bool> observeHealth{true};
    std::atomic<bool> healthSnapshotsCoherent{true};
    std::thread healthObserver(
        [&]
        {
            GameWIP::Base::setCurrentThreadName("Test Worker");

            while(observeHealth.load(std::memory_order_acquire))
            {
                const Logger::Types::Health::Snapshot snapshot = Logger::getHealth();
                const bool healthy = snapshot.state == Logger::Types::Health::State::Healthy &&
                                     snapshot.effectiveOutput == Logger::Types::OutputMode::File &&
                                     snapshot.lastFailureSource == Logger::Types::Health::FailureSource::None &&
                                     snapshot.lastError == GameWIP::Status::Types::Code::Success && snapshot.failureCount == 0;
                const bool failed = snapshot.state == Logger::Types::Health::State::Disabled &&
                                    snapshot.effectiveOutput == Logger::Types::OutputMode::None &&
                                    snapshot.lastFailureSource == Logger::Types::Health::FailureSource::File &&
                                    snapshot.lastError != GameWIP::Status::Types::Code::Success && snapshot.failureCount > 0;

                if(!healthy && !failed)
                {
                    healthSnapshotsCoherent.store(false, std::memory_order_release);
                }
            }
        });
    GameWIP::Logger::Internal::TestHooks::forceNextFileWriteFailure();
    Logger::info(kTestSource, "worker failure");
    static_cast<void>(Logger::flush(2s));
    observeHealth.store(false, std::memory_order_release);
    healthObserver.join();
    context.expectTrue("concurrent health snapshots remain coherent", healthSnapshotsCoherent.load(std::memory_order_acquire));
    const Logger::Types::Health::Snapshot failedHealth = Logger::getHealth();
    context.expectTrue("health records failure count", failedHealth.failureCount > 0);
    Logger::resetStats();
    const Logger::Types::Health::Snapshot healthAfterStatsReset = Logger::getHealth();
    context.expectEq("resetStats preserves health state", healthAfterStatsReset.state, failedHealth.state);
    context.expectEq("resetStats preserves health source", healthAfterStatsReset.lastFailureSource, failedHealth.lastFailureSource);
    context.expectEq("resetStats preserves health error", healthAfterStatsReset.lastError, failedHealth.lastError);
    context.expectEq("resetStats preserves health native code", healthAfterStatsReset.lastNativeCode, failedHealth.lastNativeCode);
    context.expectEq("resetStats preserves health count", healthAfterStatsReset.failureCount, failedHealth.failureCount);
#endif

    // Verify shutdown and reinitialization begin distinct health epochs.
    const auto shutdownStatus = Logger::shutdown();
    context.expectFalse("shutdown always stops Logger", Logger::running());
    context.expectEq("shutdown health disabled", Logger::getHealth().state, Logger::Types::Health::State::Disabled);
    context.expectTrue("shutdown succeeds", shutdownStatus.ok());

    const Logger::Types::Init::Result reinit = Logger::init(makeConsoleConfig());
    expectStarted(context, "health epoch reinit", reinit);
    const Logger::Types::Health::Snapshot reset = Logger::getHealth();
    context.expectEq("new init resets health state", reset.state, Logger::Types::Health::State::Healthy);
    context.expectEq("new init resets failure count", reset.failureCount, std::uint64_t{0});
    context.expectEq("new init resets failure source", reset.lastFailureSource, Logger::Types::Health::FailureSource::None);
}
