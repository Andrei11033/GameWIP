/// @file manager.cpp
/// @brief Implements synchronous Manager calls and owned worker routing.

#include "window_manager/window_manager.h"

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
#include "window_manager/internal/test_hooks.h"
#endif

#include "status/result.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifndef WINDOW_MANAGER_HAS_INPUT_DESKTOP
#define WINDOW_MANAGER_HAS_INPUT_DESKTOP 0
#endif
#ifndef WINDOW_MANAGER_INTERNAL_TEST_HOOKS
#define WINDOW_MANAGER_INTERNAL_TEST_HOOKS 0
#endif

#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
#include "input/desktop/attachment.h"
#endif

namespace GameWIP::WindowManager::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;
        using GameWIP::Status::Types::Status;

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
        std::atomic_bool shouldFailNextInputCapture{false};
        std::atomic_bool shouldFailNextWindowOpen{false};
        std::atomic_bool shouldFailNextActionProcessor{false};
#endif

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }

        class Worker final
        {
        public:
            using Callback = void (*)(void *);

            explicit Worker(const void *owner) noexcept
                : owner_(owner)
            {
            }

            Worker(const Worker &) = delete;
            Worker &operator=(const Worker &) = delete;

            ~Worker() noexcept
            {
                stop();
            }

            [[nodiscard]] Status start() noexcept
            {
                std::scoped_lock lock(mutex_);
                if(thread_.joinable())
                {
                    return stopping_ ? failure(Code::NotOpen) : Status{};
                }

                stopping_ = false;
                try
                {
                    thread_ = std::thread(
                        [this]
                        {
                            run();
                        });
                    return {};
                }
                catch(const std::bad_alloc &)
                {
                    return failure(Code::OutOfMemory);
                }
                catch(const std::system_error &)
                {
                    return failure(Code::ResourceBusy);
                }
                catch(...)
                {
                    return failure(Code::Unknown);
                }
            }

            [[nodiscard]] Status submit(Callback callback, void *context) noexcept
            {
                const Status startStatus = start();
                if(!startStatus.ok())
                {
                    return startStatus;
                }
                return enqueue({.callback = callback, .context = context});
            }

            [[nodiscard]] Status invoke(Callback callback, void *context) noexcept
            {
                if(isExecutingWorker(this))
                {
                    return failure(Code::ResourceBusy);
                }

                const Status startStatus = start();
                if(!startStatus.ok())
                {
                    return startStatus;
                }

                Waiter waiter{};
                const Status enqueueStatus = enqueue({.callback = callback, .context = context, .waiter = &waiter});
                if(!enqueueStatus.ok())
                {
                    return enqueueStatus;
                }

                std::unique_lock lock(waiter.mutex);
                waiter.condition.wait(
                    lock,
                    [&waiter]
                    {
                        return waiter.complete;
                    });
                return waiter.status;
            }

            void stop() noexcept
            {
                {
                    std::scoped_lock lock(mutex_);
                    if(!thread_.joinable())
                    {
                        return;
                    }
                    stopping_ = true;
                }
                condition_.notify_all();
                if(thread_.get_id() != std::this_thread::get_id())
                {
                    thread_.join();
                }
            }

            [[nodiscard]] static bool isExecuting(const void *owner) noexcept
            {
                return activeOwner_ == owner;
            }

            [[nodiscard]] static bool isExecutingWorker(const Worker *worker) noexcept
            {
                return activeWorker_ == worker;
            }

        private:
            struct Waiter
            {
                std::mutex mutex{};
                std::condition_variable condition{};
                bool complete = false;
                Status status{};
            };

            struct Task
            {
                Callback callback = nullptr;
                void *context = nullptr;
                Waiter *waiter = nullptr;
            };

            [[nodiscard]] Status enqueue(Task task) noexcept
            {
                try
                {
                    {
                        std::scoped_lock lock(mutex_);
                        if(stopping_)
                        {
                            return failure(Code::NotOpen);
                        }

                        if(hasPendingTask_)
                        {
                            return failure(Code::ResourceBusy);
                        }
                        pendingTask_ = task;
                        hasPendingTask_ = true;
                    }
                    condition_.notify_one();
                    return {};
                }
                catch(const std::bad_alloc &)
                {
                    return failure(Code::OutOfMemory);
                }
                catch(...)
                {
                    return failure(Code::Unknown);
                }
            }

            void run() noexcept
            {
                const void *previousOwner = activeOwner_;
                const Worker *previousWorker = activeWorker_;
                activeOwner_ = owner_;
                activeWorker_ = this;
                for(;;)
                {
                    Task task{};
                    {
                        std::unique_lock lock(mutex_);
                        condition_.wait(
                            lock,
                            [this]
                            {
                                return stopping_ || hasPendingTask_;
                            });
                        if(!hasPendingTask_ && stopping_)
                        {
                            break;
                        }
                        task = pendingTask_;
                        pendingTask_ = {};
                        hasPendingTask_ = false;
                    }

                    Status taskStatus{};
                    try
                    {
                        if(task.callback != nullptr)
                        {
                            task.callback(task.context);
                        }
                    }
                    catch(const std::bad_alloc &)
                    {
                        taskStatus = failure(Code::OutOfMemory);
                    }
                    catch(...)
                    {
                        taskStatus = failure(Code::Unknown);
                    }

                    if(task.waiter != nullptr)
                    {
                        std::scoped_lock lock(task.waiter->mutex);
                        task.waiter->status = taskStatus;
                        task.waiter->complete = true;
                        // The waiter is stack-owned. Notify before releasing its mutex so a spurious wake
                        // cannot observe completion and destroy the condition variable before this call.
                        task.waiter->condition.notify_one();
                    }
                }
                activeOwner_ = previousOwner;
                activeWorker_ = previousWorker;
            }

            const void *owner_ = nullptr;
            std::mutex mutex_{};
            std::condition_variable condition_{};
            Task pendingTask_{};
            bool hasPendingTask_ = false;
            bool stopping_ = false;
            std::thread thread_{};
            static thread_local const void *activeOwner_;
            static thread_local const Worker *activeWorker_;
        };

        thread_local const void *Worker::activeOwner_ = nullptr;
        thread_local const Worker *Worker::activeWorker_ = nullptr;

        template <typename Callback>
        [[nodiscard]] auto invokeResult(Worker &worker, Callback &&callback) noexcept -> std::invoke_result_t<std::remove_reference_t<Callback> &>
        {
            using CallbackType = std::remove_reference_t<Callback>;
            using ReturnType = std::invoke_result_t<CallbackType &>;
            struct CallState
            {
                CallbackType *callback = nullptr;
                std::optional<ReturnType> result{};
            } call{.callback = std::addressof(callback)};

            const Status status = worker.invoke(
                [](void *context)
                {
                    auto *callState = static_cast<CallState *>(context);
                    callState->result.emplace((*callState->callback)());
                },
                &call);
            if(!status.ok())
            {
                return ReturnType::failure(status);
            }
            return call.result.has_value() ? std::move(*call.result) : ReturnType::failure(failure(Code::Unknown));
        }

        struct ManagedAction;
        struct ActionFrameBatch;

        struct ActionWorkerGroup
        {
            explicit ActionWorkerGroup(const void *owner) noexcept
                : worker(owner)
            {
            }

            Worker worker;
            std::vector<ManagedAction *> processors{};
            ActionFrameBatch *batch = nullptr;
        };

        struct ManagedAction
        {
            std::unique_ptr<Action::Processor> processor{};
            Action::Types::UpdateScope scope{};
            ActionWorkerGroup *group = nullptr;
            std::unique_ptr<ActionWorkerGroup> dedicatedGroup{};
        };

        struct ActionFrameBatch
        {
            const Input::Types::Frame *frame = nullptr;
            std::span<const Input::Types::DeviceInfo> devices{};
            Action::Types::Seconds elapsed{};
            std::mutex mutex{};
            std::condition_variable condition{};
            std::size_t remaining = 0;
            Status firstFailure{};
        };

        struct WindowRecord
        {
            std::unique_ptr<Desktop::Window> window{};
            Types::WindowInfo info{};
            Types::ClosePolicy closePolicy = Types::ClosePolicy::RoleDefault;
            bool extension = false;
            bool closeRequestReported = false;
            std::unique_ptr<ManagedAction> action{};
        };

        void recordActionFailure(ActionFrameBatch &batch, Status status) noexcept
        {
            std::scoped_lock lock(batch.mutex);
            if(batch.firstFailure.ok())
            {
                batch.firstFailure = std::move(status);
            }
        }

        void updateActionGroup(void *context) noexcept
        {
            auto *group = static_cast<ActionWorkerGroup *>(context);
            ActionFrameBatch *batch = group == nullptr ? nullptr : group->batch;
            if(group == nullptr || batch == nullptr || batch->frame == nullptr)
            {
                return;
            }

            for(ManagedAction *action : group->processors)
            {
                if(action == nullptr || action->processor == nullptr)
                {
                    continue;
                }
                try
                {
                    const auto result = action->processor->update(*batch->frame, batch->devices, batch->elapsed, action->scope);
                    if(!result.ok())
                    {
                        recordActionFailure(*batch, result.status());
                    }
                }
                catch(const std::bad_alloc &)
                {
                    recordActionFailure(*batch, failure(Code::OutOfMemory));
                }
                catch(...)
                {
                    recordActionFailure(*batch, failure(Code::Unknown));
                }
            }

            std::scoped_lock lock(batch->mutex);
            if(batch->remaining != 0)
            {
                --batch->remaining;
            }
            // The batch is stack-owned by updateProcessors; notify before unlocking to keep it alive.
            batch->condition.notify_one();
        }
    } // namespace

    struct ManagerState
    {
        explicit ManagerState(Types::Settings managerSettings) noexcept
            : settings(std::move(managerSettings))
        {
        }

        [[nodiscard]] Status ensureDesktopWorker() noexcept
        {
            if(desktopWorker == nullptr)
            {
                desktopWorker.reset(new (std::nothrow) Worker(this));
                if(desktopWorker == nullptr)
                {
                    return failure(Code::OutOfMemory);
                }
            }
            return desktopWorker->start();
        }

        [[nodiscard]] bool hasInputDemand() const noexcept
        {
            return std::any_of(
                windows.begin(),
                windows.end(),
                [](const auto &record)
                {
                    return record->info.inputSurface.has_value() || record->action != nullptr;
                });
        }

        [[nodiscard]] WindowRecord *findWindow(Desktop::Types::WindowId id) noexcept
        {
            const auto found = std::find_if(
                windows.begin(),
                windows.end(),
                [id](const auto &candidate)
                {
                    return candidate->info.id == id;
                });
            return found == windows.end() ? nullptr : found->get();
        }

        [[nodiscard]] const WindowRecord *findWindow(Desktop::Types::WindowId id) const noexcept
        {
            const auto found = std::find_if(
                windows.begin(),
                windows.end(),
                [id](const auto &candidate)
                {
                    return candidate->info.id == id;
                });
            return found == windows.end() ? nullptr : found->get();
        }

        [[nodiscard]] WindowRecord *mainRecord() noexcept
        {
            const auto found = std::find_if(
                windows.begin(),
                windows.end(),
                [](const auto &candidate)
                {
                    return candidate->info.role == Types::WindowRole::Main;
                });
            return found == windows.end() ? nullptr : found->get();
        }

        [[nodiscard]] Status ensureInputSystem() noexcept
        {
            if(inputSystem != nullptr && inputSystem->isOpen())
            {
                return {};
            }

            std::unique_ptr<Input::System> created(new (std::nothrow) Input::System{});
            if(created == nullptr)
            {
                return failure(Code::OutOfMemory);
            }
            if(settings.inputSetup != nullptr)
            {
                try
                {
                    const auto setupStatus = settings.inputSetup(*created, settings.inputSetupContext);
                    if(!setupStatus.ok())
                    {
                        return setupStatus.status();
                    }
                }
                catch(const std::bad_alloc &)
                {
                    return failure(Code::OutOfMemory);
                }
                catch(...)
                {
                    return failure(Code::Unknown);
                }
            }
            const auto openStatus = created->open(settings.input);
            if(!openStatus.ok())
            {
                if(created->isOpen())
                {
                    inputSystem = std::move(created);
                }
                return openStatus.status();
            }
            inputSystem = std::move(created);
            return {};
        }

        [[nodiscard]] Result<Input::Types::SurfaceId> attachInput(WindowRecord &record) noexcept
        {
            const Status systemStatus = ensureInputSystem();
            if(!systemStatus.ok())
            {
                return Result<Input::Types::SurfaceId>::failure(systemStatus);
            }

#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
            if(attachment == nullptr)
            {
                attachment.reset(new (std::nothrow) Input::Attachment{});
                if(attachment == nullptr)
                {
                    return Result<Input::Types::SurfaceId>::failure(failure(Code::OutOfMemory));
                }
            }
            return attachment->attach(*inputSystem, *record.window);
#else
            (void)record;
            return Result<Input::Types::SurfaceId>::failure(failure(Code::Unsupported));
#endif
        }

        [[nodiscard]] Status queryInputBackends(std::vector<Input::Types::BackendInfo> &outBackends) noexcept
        {
            if(inputSystem == nullptr || !inputSystem->isOpen())
            {
                return failure(Code::NotOpen);
            }
            try
            {
#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
                if(attachment != nullptr && attachment->isAttached())
                {
                    const auto attachedBackends = attachment->backends();
                    if(!attachedBackends.ok())
                    {
                        return attachedBackends.status();
                    }
                    outBackends = attachedBackends.value();
                    return {};
                }
#endif
                const auto backends = inputSystem->backends();
                if(!backends.ok())
                {
                    return backends.status();
                }
                outBackends = backends.value();
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        [[nodiscard]] Status addAction(WindowRecord &record, Types::ActionSettings settingsValue) noexcept
        {
#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
            if(shouldFailNextActionProcessor.exchange(false))
            {
                return failure(Code::ResourceBusy);
            }
#endif
            if(settingsValue.worker.has_value() && *settingsValue.worker != Types::ActionWorkerMode::Shared &&
               *settingsValue.worker != Types::ActionWorkerMode::Dedicated)
            {
                return failure(Code::InvalidArgument);
            }
            if(settings.actionWorker != Types::ActionWorkerMode::Shared && settings.actionWorker != Types::ActionWorkerMode::Dedicated)
            {
                return failure(Code::InvalidArgument);
            }

            Action::Profile profile{};
            if(settingsValue.profile.has_value())
            {
                profile = std::move(*settingsValue.profile);
            }
            else
            {
                auto defaultProfile = settingsValue.map.makeDefaultProfile();
                if(!defaultProfile.ok())
                {
                    return defaultProfile.status();
                }
                profile = std::move(defaultProfile).value();
            }

            auto processorResult = Action::Processor::create(settingsValue.map, std::move(profile));
            if(!processorResult.ok())
            {
                return processorResult.status();
            }

            try
            {
                auto managed = std::make_unique<ManagedAction>();
                managed->processor = std::make_unique<Action::Processor>(std::move(processorResult).value());
                managed->scope.surface = record.info.inputSurface.value_or(Input::Types::SurfaceId{});
                managed->scope.includeDeviceWide = settingsValue.includeDeviceWide.value_or(record.info.role == Types::WindowRole::Main);

                const Types::ActionWorkerMode workerMode = settingsValue.worker.value_or(settings.actionWorker);
                ActionWorkerGroup *group = nullptr;
                bool createdSharedGroup = false;
                if(workerMode == Types::ActionWorkerMode::Shared)
                {
                    if(sharedActionGroup == nullptr)
                    {
                        sharedActionGroup.reset(new (std::nothrow) ActionWorkerGroup(this));
                        if(sharedActionGroup == nullptr)
                        {
                            return failure(Code::OutOfMemory);
                        }
                        createdSharedGroup = true;
                    }
                    group = sharedActionGroup.get();
                }
                else
                {
                    managed->dedicatedGroup.reset(new (std::nothrow) ActionWorkerGroup(this));
                    if(managed->dedicatedGroup == nullptr)
                    {
                        return failure(Code::OutOfMemory);
                    }
                    group = managed->dedicatedGroup.get();
                }

                const Status workerStatus = group->worker.start();
                if(!workerStatus.ok())
                {
                    if(createdSharedGroup)
                    {
                        sharedActionGroup.reset();
                    }
                    return workerStatus;
                }

                const bool newActiveGroup = group->processors.empty();
                if(newActiveGroup)
                {
                    try
                    {
                        activeActionGroups.reserve(activeActionGroups.size() + 1U);
                        activeActionGroups.push_back(group);
                    }
                    catch(...)
                    {
                        if(createdSharedGroup)
                        {
                            sharedActionGroup.reset();
                        }
                        return failure(Code::OutOfMemory);
                    }
                }

                try
                {
                    group->processors.reserve(group->processors.size() + 1U);
                }
                catch(...)
                {
                    if(newActiveGroup)
                    {
                        std::erase(activeActionGroups, group);
                    }
                    if(createdSharedGroup)
                    {
                        sharedActionGroup.reset();
                    }
                    return failure(Code::OutOfMemory);
                }

                managed->group = group;
                record.action = std::move(managed);
                group->processors.push_back(record.action.get());
                record.info.hasActionProcessor = true;
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        [[nodiscard]] Result<Types::OpenResult> openWindow(
            Types::WindowRole role,
            const Desktop::Types::Description &description,
            std::optional<Types::ActionSettings> actionSettings,
            Types::InputAttachmentPolicy inputPolicy,
            Types::ClosePolicy closePolicy,
            bool extension) noexcept
        {
            if(role != Types::WindowRole::Main && role != Types::WindowRole::Auxiliary)
            {
                return Result<Types::OpenResult>::failure(failure(Code::InvalidArgument));
            }
            if(closePolicy != Types::ClosePolicy::RoleDefault && closePolicy != Types::ClosePolicy::Manual)
            {
                return Result<Types::OpenResult>::failure(failure(Code::InvalidArgument));
            }
            if(inputPolicy != Types::InputAttachmentPolicy::Automatic && inputPolicy != Types::InputAttachmentPolicy::Attach &&
               inputPolicy != Types::InputAttachmentPolicy::None)
            {
                return Result<Types::OpenResult>::failure(failure(Code::InvalidArgument));
            }
            if(extension && mainRecord() == nullptr)
            {
                return Result<Types::OpenResult>::failure(failure(Code::NotOpen));
            }
            if(role == Types::WindowRole::Main && mainRecord() != nullptr)
            {
                return Result<Types::OpenResult>::failure(failure(Code::AlreadyExists));
            }

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
            if(shouldFailNextWindowOpen.exchange(false))
            {
                return Result<Types::OpenResult>::failure(failure(Code::ResourceBusy));
            }
#endif

            bool inserted = false;
            WindowRecord *insertedRecord = nullptr;
            Desktop::Types::WindowId openedWindow{};
            const bool requestedInput =
                inputPolicy == Types::InputAttachmentPolicy::Attach ||
                (inputPolicy == Types::InputAttachmentPolicy::Automatic && (role == Types::WindowRole::Main || actionSettings.has_value())) ||
                actionSettings.has_value();
            const bool requestedAction = actionSettings.has_value();
            try
            {
                windows.reserve(windows.size() + 1U);
                auto record = std::make_unique<WindowRecord>();
                record->window.reset(new (std::nothrow) Desktop::Window{});
                if(record->window == nullptr)
                {
                    return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
                }
                record->info.role = role;
                record->closePolicy = closePolicy;
                record->extension = extension;

                const auto openStatus = record->window->open(description);
                if(!openStatus.ok())
                {
                    return Result<Types::OpenResult>::failure(openStatus.status());
                }
                record->info.id = record->window->id();
                openedWindow = record->info.id;

                WindowRecord *recordPointer = record.get();
                windows.push_back(std::move(record));
                inserted = true;
                insertedRecord = recordPointer;
                Types::OpenResult result{.window = recordPointer->info.id, .role = role};

                const bool shouldAttach =
                    inputPolicy == Types::InputAttachmentPolicy::Attach ||
                    (inputPolicy == Types::InputAttachmentPolicy::Automatic && (role == Types::WindowRole::Main || actionSettings.has_value()));
                const bool needsInput = shouldAttach || actionSettings.has_value();
                if(needsInput)
                {
                    const Status inputSystemStatus = ensureInputSystem();
                    if(!inputSystemStatus.ok())
                    {
                        result.inputFailure = inputSystemStatus;
                    }
                    else if(shouldAttach)
                    {
                        const auto attached = attachInput(*recordPointer);
                        if(!attached.ok())
                        {
                            result.inputFailure = attached.status();
                        }
                        else if(!attached.value().isValid())
                        {
                            result.inputFailure = failure(Code::Unknown);
                        }
                        else
                        {
                            recordPointer->info.inputSurface = attached.value();
                            result.inputSurface = attached.value();
                        }
                    }
                }

                if(actionSettings.has_value())
                {
                    const Status actionStatus = addAction(*recordPointer, std::move(*actionSettings));
                    if(!actionStatus.ok())
                    {
                        result.actionFailure = actionStatus;
                    }
                }

                try
                {
                    std::vector<Input::Types::BackendInfo> backendInfo;
                    const Status backendStatus = queryInputBackends(backendInfo);
                    if(backendStatus.ok())
                    {
                        result.inputBackends = std::move(backendInfo);
                    }
                    else if(needsInput && !result.inputFailure.has_value())
                    {
                        result.inputFailure = backendStatus;
                    }
                }
                catch(const std::bad_alloc &)
                {
                    if(needsInput && !result.inputFailure.has_value())
                    {
                        result.inputFailure = failure(Code::OutOfMemory);
                    }
                }

                return Result<Types::OpenResult>::success(std::move(result));
            }
            catch(const std::bad_alloc &)
            {
                if(inserted)
                {
                    Types::OpenResult result{.window = openedWindow, .role = role, .inputSurface = insertedRecord->info.inputSurface};
                    if(requestedInput && !insertedRecord->info.inputSurface.has_value())
                    {
                        result.inputFailure = failure(Code::OutOfMemory);
                    }
                    if(requestedAction && !insertedRecord->info.hasActionProcessor)
                    {
                        result.actionFailure = failure(Code::OutOfMemory);
                    }
                    return Result<Types::OpenResult>::success(std::move(result));
                }
                return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
            }
            catch(...)
            {
                if(inserted)
                {
                    Types::OpenResult result{.window = openedWindow, .role = role, .inputSurface = insertedRecord->info.inputSurface};
                    if(requestedInput && !insertedRecord->info.inputSurface.has_value())
                    {
                        result.inputFailure = failure(Code::Unknown);
                    }
                    if(requestedAction && !insertedRecord->info.hasActionProcessor)
                    {
                        result.actionFailure = failure(Code::Unknown);
                    }
                    return Result<Types::OpenResult>::success(std::move(result));
                }
                return Result<Types::OpenResult>::failure(failure(Code::Unknown));
            }
        }

        [[nodiscard]] Status removeAction(WindowRecord &record) noexcept
        {
            if(record.action == nullptr)
            {
                record.info.hasActionProcessor = false;
                return {};
            }

            ManagedAction *action = record.action.get();
            ActionWorkerGroup *group = action->group;
            if(group != nullptr && action->processor != nullptr)
            {
                const Status resetStatus = group->worker.invoke(
                    [](void *context)
                    {
                        auto *managed = static_cast<ManagedAction *>(context);
                        managed->processor.reset();
                    },
                    action);
                if(!resetStatus.ok())
                {
                    return resetStatus;
                }
            }

            if(group != nullptr)
            {
                std::erase(group->processors, action);
                action->group = nullptr;
                if(group->processors.empty())
                {
                    std::erase(activeActionGroups, group);
                    if(action->dedicatedGroup != nullptr)
                    {
                        action->dedicatedGroup.reset();
                    }
                    else if(sharedActionGroup.get() == group)
                    {
                        sharedActionGroup.reset();
                    }
                }
            }
            record.action.reset();
            record.info.hasActionProcessor = false;
            return {};
        }

        [[nodiscard]] Status closeRecord(Desktop::Types::WindowId id, bool mainClose = false) noexcept
        {
            WindowRecord *record = findWindow(id);
            if(record == nullptr)
            {
                return failure(Code::NotFound);
            }
            if(record->info.role == Types::WindowRole::Main && !mainClose)
            {
                return closeAllInternal();
            }

            const Status actionStatus = removeAction(*record);
            if(!actionStatus.ok())
            {
                return actionStatus;
            }

            if(record->info.inputSurface.has_value())
            {
#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
                if(attachment != nullptr && attachment->isAttached())
                {
                    const auto detachStatus = attachment->detach(*record->info.inputSurface);
                    if(!detachStatus.ok())
                    {
                        return detachStatus.status();
                    }
                }
#endif
                record->info.inputSurface.reset();
            }

            const auto windowStatus = record->window->close();
            if(!windowStatus.ok())
            {
                return windowStatus.status();
            }

            std::erase_if(
                windows,
                [id](const auto &candidate)
                {
                    return candidate->info.id == id;
                });
            if(focused == id)
            {
                focused.reset();
            }
            return hasInputDemand() ? Status{} : closeInputSystem();
        }

        [[nodiscard]] Status closeInputSystem() noexcept
        {
#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
            if(attachment != nullptr)
            {
                const auto detachStatus = attachment->detach();
                if(!detachStatus.ok())
                {
                    return detachStatus.status();
                }
                attachment.reset();
            }
#endif
            if(inputSystem != nullptr)
            {
                const auto closeStatus = inputSystem->close();
                if(!closeStatus.ok())
                {
                    return closeStatus.status();
                }
                inputSystem.reset();
            }
            currentDevices = {};
            frame = Input::Types::Frame{};
            return {};
        }

        [[nodiscard]] Status closeAllInternal() noexcept
        {
            Status firstFailure{};
            for(std::size_t index = windows.size(); index > 0;)
            {
                const Desktop::Types::WindowId id = windows[--index]->info.id;
                const Status status = closeRecord(id, true);
                if(!status.ok() && firstFailure.ok())
                {
                    firstFailure = status;
                }
            }
            if(windows.empty())
            {
                const Status inputStatus = closeInputSystem();
                if(!inputStatus.ok() && firstFailure.ok())
                {
                    firstFailure = inputStatus;
                }
            }
            return firstFailure;
        }

        [[nodiscard]] Status queueCloseRequest(WindowRecord &record) noexcept
        {
            const auto found = std::find_if(
                pendingCloseRequests.begin(),
                pendingCloseRequests.end(),
                [&record](const Types::CloseRequest &request)
                {
                    return request.window == record.info.id;
                });
            if(found != pendingCloseRequests.end())
            {
                return {};
            }
            try
            {
                pendingCloseRequests.push_back({.window = record.info.id});
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
        }

        [[nodiscard]] Status processCloseRequests() noexcept
        {
            for(std::size_t index = windows.size(); index > 0;)
            {
                WindowRecord *record = windows[--index].get();
                if(!record->window->isOpen())
                {
                    const Desktop::Types::WindowId id = record->info.id;
                    const Status queueStatus = queueCloseRequest(*record);
                    if(!queueStatus.ok())
                    {
                        return queueStatus;
                    }
                    if(record->info.role == Types::WindowRole::Main)
                    {
                        return closeAllInternal();
                    }
                    const Status closeStatus = closeRecord(id, true);
                    if(!closeStatus.ok())
                    {
                        return closeStatus;
                    }
                    continue;
                }
                if(!record->window->hasCloseRequest())
                {
                    continue;
                }

                if(record->closePolicy == Types::ClosePolicy::Manual)
                {
                    if(record->closeRequestReported)
                    {
                        continue;
                    }
                    const Status queueStatus = queueCloseRequest(*record);
                    if(!queueStatus.ok())
                    {
                        return queueStatus;
                    }
                    record->closeRequestReported = true;
                    continue;
                }

                const Status queueStatus = queueCloseRequest(*record);
                if(!queueStatus.ok())
                {
                    return queueStatus;
                }
                if(record->info.role == Types::WindowRole::Main)
                {
                    return closeAllInternal();
                }
                const Desktop::Types::WindowId id = record->info.id;
                const Status closeStatus = closeRecord(id, true);
                if(!closeStatus.ok())
                {
                    return closeStatus;
                }
            }
            return {};
        }

        [[nodiscard]] Status mirrorMainPresentation() noexcept
        {
            WindowRecord *main = mainRecord();
            if(main == nullptr)
            {
                return {};
            }

            const bool minimized = main->window->presentationState() == Desktop::Types::PresentationState::Minimized;
            Status firstFailure{};
            for(const auto &candidate : windows)
            {
                WindowRecord &record = *candidate;
                if(!record.extension)
                {
                    continue;
                }

                const bool extensionMinimized = record.window->presentationState() == Desktop::Types::PresentationState::Minimized;
                if(extensionMinimized == minimized)
                {
                    continue;
                }

                const auto status = minimized ? record.window->minimize() : record.window->restore();
                if(!status.ok() && firstFailure.ok())
                {
                    firstFailure = status.status();
                }
            }
            return firstFailure;
        }

        void refreshFocus() noexcept
        {
            focused.reset();
            for(const auto &record : windows)
            {
                if(record->window->isOpen() && record->window->focused())
                {
                    focused = record->info.id;
                    return;
                }
            }
        }

        [[nodiscard]] Status captureInputFrame() noexcept
        {
            if(inputSystem == nullptr || !inputSystem->isOpen())
            {
                currentDevices = {};
                frame = Input::Types::Frame{};
                return {};
            }

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
            if(shouldFailNextInputCapture.exchange(false))
            {
                return failure(Code::ResourceBusy);
            }
#endif

            const auto captureStatus = inputSystem->capture(frame);
            if(!captureStatus.ok())
            {
                return captureStatus.status();
            }
            const auto devicesResult = inputSystem->devices();
            if(!devicesResult.ok())
            {
                return devicesResult.status();
            }
            currentDevices = devicesResult.value();
            return {};
        }

        [[nodiscard]] Status updateProcessors(Action::Types::Seconds elapsed) noexcept
        {
            if(activeActionGroups.empty())
            {
                return {};
            }

            ActionFrameBatch batch{
                .frame = &frame,
                .devices = currentDevices,
                .elapsed = elapsed,
                .remaining = activeActionGroups.size(),
            };

            Status firstFailure{};
            for(ActionWorkerGroup *group : activeActionGroups)
            {
                group->batch = &batch;
                const Status submitStatus = group->worker.submit(&updateActionGroup, group);
                if(!submitStatus.ok())
                {
                    std::scoped_lock lock(batch.mutex);
                    if(firstFailure.ok())
                    {
                        firstFailure = submitStatus;
                    }
                    if(batch.remaining != 0)
                    {
                        --batch.remaining;
                    }
                }
            }

            {
                std::unique_lock lock(batch.mutex);
                batch.condition.wait(
                    lock,
                    [&batch]
                    {
                        return batch.remaining == 0;
                    });
                if(firstFailure.ok() && !batch.firstFailure.ok())
                {
                    firstFailure = batch.firstFailure;
                }
            }
            return firstFailure;
        }

        [[nodiscard]] Result<Types::UpdateResult> update(Action::Types::Seconds elapsed) noexcept
        {
            const auto pumpStatus = Desktop::Events::poll();
            if(!pumpStatus.ok())
            {
                return Result<Types::UpdateResult>::failure(pumpStatus.status());
            }

            Types::UpdateResult result{};
            result.desktopEventsDropped = pumpStatus.value().eventsDropped;
            const Status closeStatus = processCloseRequests();
            if(!closeStatus.ok())
            {
                return Result<Types::UpdateResult>::failure(closeStatus);
            }
            refreshFocus();
            const Status mirrorStatus = mirrorMainPresentation();
            if(!mirrorStatus.ok())
            {
                return Result<Types::UpdateResult>::failure(mirrorStatus);
            }
            lastInputElapsed = elapsed;
            const Status inputStatus = captureInputFrame();
            if(!inputStatus.ok())
            {
                const float total = pendingActionElapsed.count() + elapsed.count();
                pendingActionElapsed = Action::Types::Seconds{
                    std::isfinite(total) ? total : std::numeric_limits<float>::max()};
                result.inputFailure = inputStatus;
                return Result<Types::UpdateResult>::success(std::move(result));
            }
            result.inputCaptured = inputSystem != nullptr && inputSystem->isOpen();

            const float totalElapsed = pendingActionElapsed.count() + elapsed.count();
            const Action::Types::Seconds actionElapsed{
                std::isfinite(totalElapsed) ? totalElapsed : std::numeric_limits<float>::max()};
            pendingActionElapsed = Action::Types::Seconds{};
            lastActionElapsed = actionElapsed;
            const Status actionStatus = updateProcessors(actionElapsed);
            if(!actionStatus.ok())
            {
                return Result<Types::UpdateResult>::failure(actionStatus);
            }
            result.actionProcessorsUpdated = !activeActionGroups.empty();
            return Result<Types::UpdateResult>::success(std::move(result));
        }

        Types::Settings settings{};
        std::mutex apiMutex{};
        std::unique_ptr<Worker> desktopWorker{};
        std::unique_ptr<Input::System> inputSystem{};
#if WINDOW_MANAGER_HAS_INPUT_DESKTOP
        std::unique_ptr<Input::Attachment> attachment{};
#endif
        std::vector<std::unique_ptr<WindowRecord>> windows{};
        std::vector<Types::CloseRequest> pendingCloseRequests{};
        std::optional<Desktop::Types::WindowId> focused{};
        std::unique_ptr<ActionWorkerGroup> sharedActionGroup{};
        std::vector<ActionWorkerGroup *> activeActionGroups{};
        Input::Types::Frame frame{};
        std::span<const Input::Types::DeviceInfo> currentDevices{};
        Action::Types::Seconds lastInputElapsed{};
        Action::Types::Seconds lastActionElapsed{};
        Action::Types::Seconds pendingActionElapsed{};
    };

    template <typename Callback>
    [[nodiscard]] auto dispatch(ManagerState &state, Callback &&callback) noexcept -> std::invoke_result_t<std::remove_reference_t<Callback> &>
    {
        using ReturnType = std::invoke_result_t<std::remove_reference_t<Callback> &>;
        if(Worker::isExecuting(&state))
        {
            return ReturnType::failure(failure(Code::ResourceBusy));
        }

        std::scoped_lock lock(state.apiMutex);
        const Status workerStatus = state.ensureDesktopWorker();
        if(!workerStatus.ok())
        {
            return ReturnType::failure(workerStatus);
        }
        return invokeResult(*state.desktopWorker, std::forward<Callback>(callback));
    }

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
    namespace TestHooks
    {
        void resetFailures() noexcept
        {
            shouldFailNextInputCapture.store(false);
            shouldFailNextWindowOpen.store(false);
            shouldFailNextActionProcessor.store(false);
        }

        void failNextInputCapture() noexcept
        {
            shouldFailNextInputCapture.store(true);
        }

        void failNextWindowOpen() noexcept
        {
            shouldFailNextWindowOpen.store(true);
        }

        void failNextActionProcessor() noexcept
        {
            shouldFailNextActionProcessor.store(true);
        }
    } // namespace TestHooks
#endif
} // namespace GameWIP::WindowManager::Internal

namespace GameWIP::WindowManager
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;
        using GameWIP::Status::Types::Status;
        using Internal::ManagerState;

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }
    } // namespace

    Manager::Manager() noexcept
        : Manager(Types::Settings{})
    {
    }

    Manager::Manager(Types::Settings settings) noexcept
    {
        try
        {
            state_.reset(new (std::nothrow) Internal::ManagerState(std::move(settings)));
        }
        catch(...)
        {
            state_.reset();
        }
    }

    Manager::~Manager() noexcept
    {
        if(state_ == nullptr)
        {
            return;
        }

        if(Internal::Worker::isExecuting(state_.get()))
        {
            [[maybe_unused]] auto *abandonedState = state_.release();
            return;
        }

        if(state_->desktopWorker == nullptr)
        {
            return;
        }

        std::scoped_lock lock(state_->apiMutex);
        const Status workerStatus = state_->desktopWorker->start();
        if(workerStatus.ok())
        {
            const auto closeStatus = Internal::invokeResult(
                *state_->desktopWorker,
                [this]
                {
                    const Status status = state_->closeAllInternal();
                    return status.ok() ? Result<void>::success() : Result<void>::failure(status);
                });
            if(closeStatus.ok())
            {
                state_->desktopWorker->stop();
                return;
            }
        }

        // Keep owner-affine native objects and callback contexts alive if cleanup could not be confirmed.
        [[maybe_unused]] auto *abandonedState = state_.release();
    }

    Result<Types::OpenResult> Manager::open(
        Types::WindowRole role,
        Desktop::Types::Description description,
        std::optional<Types::ActionSettings> action,
        Types::InputAttachmentPolicy input,
        Types::ClosePolicy close) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this, role, description = std::move(description), action = std::move(action), input, close] mutable
            {
                return state_->openWindow(role, description, std::move(action), input, close, false);
            });
    }

    Result<Types::OpenResult> Manager::openMain(
        Desktop::Types::Description description,
        std::optional<Types::ActionSettings> action,
        Types::ClosePolicy close) noexcept
    {
        description.activation.visible = true;
        description.activation.focusable = true;
        description.activation.requestFocus = true;
        return open(Types::WindowRole::Main, std::move(description), std::move(action), Types::InputAttachmentPolicy::Attach, close);
    }

    Result<Types::OpenResult> Manager::openExtension(
        Desktop::Types::Display::MonitorId monitor,
        Desktop::Types::Description description,
        Types::ClosePolicy close) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
        }
        description.initialWindowMode = Desktop::Types::WindowModes::borderlessFullscreen(monitor);
        description.presentation = Desktop::Types::PresentationState::Normal;
        description.owner.reset();
        description.activation.visible = true;
        description.activation.focusable = false;
        description.activation.requestFocus = false;
        return Internal::dispatch(
            *state_,
            [this, description = std::move(description), close]
            {
                return state_->openWindow(Types::WindowRole::Auxiliary, description, std::nullopt, Types::InputAttachmentPolicy::None, close, true);
            });
    }

    Result<Types::OpenResult> Manager::openTool(
        Desktop::Types::Description description,
        std::optional<Types::ActionSettings> action,
        Types::ClosePolicy close) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
        }
        description.activation.visible = true;
        description.activation.focusable = true;
        description.activation.requestFocus = false;
        return Internal::dispatch(
            *state_,
            [this, description = std::move(description), action = std::move(action), close] mutable
            {
                if(!description.owner.has_value())
                {
                    const auto *main = state_->mainRecord();
                    if(main != nullptr)
                    {
                        description.owner = main->info.id;
                    }
                }
                return state_
                    ->openWindow(Types::WindowRole::Auxiliary, description, std::move(action), Types::InputAttachmentPolicy::Attach, close, false);
            });
    }

    Result<Types::OpenResult> Manager::openDebug(Desktop::Types::Description description, Types::ClosePolicy close) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Types::OpenResult>::failure(failure(Code::OutOfMemory));
        }
        description.activation.visible = true;
        description.activation.focusable = false;
        description.activation.requestFocus = false;
        return Internal::dispatch(
            *state_,
            [this, description = std::move(description), close] mutable
            {
                if(!description.owner.has_value())
                {
                    const auto *main = state_->mainRecord();
                    if(main != nullptr)
                    {
                        description.owner = main->info.id;
                    }
                }
                return state_->openWindow(Types::WindowRole::Auxiliary, description, std::nullopt, Types::InputAttachmentPolicy::None, close, false);
            });
    }

    Result<Types::UpdateResult> Manager::update(Action::Types::Seconds elapsed) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Types::UpdateResult>::failure(failure(Code::OutOfMemory));
        }
        if(!std::isfinite(elapsed.count()) || elapsed.count() < 0.0F)
        {
            return Result<Types::UpdateResult>::failure(failure(Code::InvalidArgument));
        }
        return Internal::dispatch(
            *state_,
            [this, elapsed]
            {
                return state_->update(elapsed);
            });
    }

    Result<void> Manager::close(Desktop::Types::WindowId window) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this, window]
            {
                const Status status = state_->closeRecord(window);
                return status.ok() ? Result<void>::success() : Result<void>::failure(status);
            });
    }

    Result<void> Manager::closeAll() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                const Status status = state_->closeAllInternal();
                return status.ok() ? Result<void>::success() : Result<void>::failure(status);
            });
    }

    Result<void> Manager::requestClose(Desktop::Types::WindowId window) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this, window]
            {
                auto *record = state_->findWindow(window);
                if(record == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }
                return record->window->requestClose();
            });
    }

    Result<std::vector<Types::CloseRequest>> Manager::takeCloseRequests() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<std::vector<Types::CloseRequest>>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                std::vector<Types::CloseRequest> result = std::move(state_->pendingCloseRequests);
                state_->pendingCloseRequests.clear();
                return Result<std::vector<Types::CloseRequest>>::success(std::move(result));
            });
    }

    Result<void> Manager::dismissCloseRequest(Desktop::Types::WindowId window) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this, window]
            {
                auto *record = state_->findWindow(window);
                if(record == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }
                if(record->closePolicy != Types::ClosePolicy::Manual)
                {
                    return Result<void>::failure(failure(Code::InvalidArgument));
                }
                const auto clearStatus = record->window->clearCloseRequest();
                if(clearStatus.ok())
                {
                    record->closeRequestReported = false;
                }
                return clearStatus;
            });
    }

    Result<void> Manager::setDeviceWideInput(Desktop::Types::WindowId window, bool enabled) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this, window, enabled]
            {
                auto *record = state_->findWindow(window);
                if(record == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }
                if(record->action == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }
                record->action->scope.includeDeviceWide = enabled;
                return Result<void>::success();
            });
    }

    Result<std::optional<Desktop::Types::WindowId>> Manager::mainWindow() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<std::optional<Desktop::Types::WindowId>>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                const auto *record = state_->mainRecord();
                return Result<std::optional<Desktop::Types::WindowId>>::success(
                    record == nullptr ? std::nullopt : std::optional<Desktop::Types::WindowId>{record->info.id});
            });
    }

    Result<std::optional<Desktop::Types::WindowId>> Manager::focusedWindow() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<std::optional<Desktop::Types::WindowId>>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                state_->refreshFocus();
                return Result<std::optional<Desktop::Types::WindowId>>::success(state_->focused);
            });
    }

    Result<std::vector<Types::WindowInfo>> Manager::windows() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<std::vector<Types::WindowInfo>>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                try
                {
                    std::vector<Types::WindowInfo> result;
                    result.reserve(state_->windows.size());
                    for(const auto &record : state_->windows)
                    {
                        result.push_back(record->info);
                    }
                    return Result<std::vector<Types::WindowInfo>>::success(std::move(result));
                }
                catch(const std::bad_alloc &)
                {
                    return Result<std::vector<Types::WindowInfo>>::failure(failure(Code::OutOfMemory));
                }
            });
    }

    Result<bool> Manager::isOpen() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<bool>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                return Result<bool>::success(!state_->windows.empty());
            });
    }

    Result<std::vector<Input::Types::BackendInfo>> Manager::inputBackends() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<std::vector<Input::Types::BackendInfo>>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                try
                {
                    std::vector<Input::Types::BackendInfo> result;
                    const Status status = state_->queryInputBackends(result);
                    if(!status.ok())
                    {
                        return Result<std::vector<Input::Types::BackendInfo>>::failure(status);
                    }
                    return Result<std::vector<Input::Types::BackendInfo>>::success(std::move(result));
                }
                catch(const std::bad_alloc &)
                {
                    return Result<std::vector<Input::Types::BackendInfo>>::failure(failure(Code::OutOfMemory));
                }
            });
    }

    Result<Input::Types::Health> Manager::inputHealth() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<Input::Types::Health>::failure(failure(Code::OutOfMemory));
        }
        return Internal::dispatch(
            *state_,
            [this]
            {
                if(state_->inputSystem == nullptr)
                {
                    return Result<Input::Types::Health>::failure(failure(Code::NotOpen));
                }
                return state_->inputSystem->health();
            });
    }

    Result<void> Manager::withWindowImpl(Desktop::Types::WindowId id, void *context, WindowCallback callback) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        if(callback == nullptr)
        {
            return Result<void>::failure(failure(Code::InvalidArgument));
        }
        return Internal::dispatch(
            *state_,
            [this, id, context, callback]
            {
                auto *record = state_->findWindow(id);
                if(record == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }
                callback(context, *record->window);
                return Result<void>::success();
            });
    }

    Result<void> Manager::withInputImpl(void *context, InputCallback callback) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        if(callback == nullptr)
        {
            return Result<void>::failure(failure(Code::InvalidArgument));
        }
        return Internal::dispatch(
            *state_,
            [this, context, callback]
            {
                if(state_->inputSystem == nullptr || !state_->inputSystem->isOpen())
                {
                    return Result<void>::failure(failure(Code::NotOpen));
                }
                const Types::InputContext inputContext{
                    .system = *state_->inputSystem,
                    .frame = state_->frame,
                    .devices = state_->currentDevices,
                    .elapsed = state_->lastInputElapsed,
                };
                callback(context, inputContext);
                return Result<void>::success();
            });
    }

    Result<void> Manager::withActionProcessorImpl(Desktop::Types::WindowId id, void *context, ActionCallback callback) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
        if(callback == nullptr)
        {
            return Result<void>::failure(failure(Code::InvalidArgument));
        }
        return Internal::dispatch(
            *state_,
            [this, id, context, callback]
            {
                auto *record = state_->findWindow(id);
                if(record == nullptr || record->action == nullptr || record->action->processor == nullptr || record->action->group == nullptr)
                {
                    return Result<void>::failure(failure(Code::NotFound));
                }

                const Types::ActionContext actionContext{
                    .frame = state_->frame,
                    .devices = state_->currentDevices,
                    .scope = record->action->scope,
                    .elapsed = state_->lastActionElapsed,
                };
                struct CallbackContext
                {
                    void *userData = nullptr;
                    ActionCallback callback = nullptr;
                    Action::Processor *processor = nullptr;
                    const Types::ActionContext *actionContext = nullptr;
                } call{
                    .userData = context,
                    .callback = callback,
                    .processor = record->action->processor.get(),
                    .actionContext = &actionContext,
                };
                const Status status = record->action->group->worker.invoke(
                    [](void *userData)
                    {
                        auto *callContext = static_cast<CallbackContext *>(userData);
                        callContext->callback(callContext->userData, *callContext->processor, *callContext->actionContext);
                    },
                    &call);
                return status.ok() ? Result<void>::success() : Result<void>::failure(status);
            });
    }
} // namespace GameWIP::WindowManager
