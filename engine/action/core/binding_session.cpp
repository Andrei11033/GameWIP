/// @file binding_session.cpp
/// @brief Coordinates filtered control capture with Action profile edits.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "status/result.h"

#include <new>
#include <utility>

namespace GameWIP::Action
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;
        using GameWIP::Status::Types::Status;

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }

        [[nodiscard]] Result<Types::Binding::Definition> capturedDefinition(
            const Internal::BindingSessionState &session,
            const Types::Binding::Captured &captured,
            Types::Binding::Source source)
        {
            if(const auto *chord = std::get_if<Types::Binding::CapturedChord>(&captured.source); chord != nullptr)
            {
                auto *binding = std::get_if<Types::Binding::Chord>(&source);
                if(binding == nullptr)
                {
                    return Result<Types::Binding::Definition>::failure(failure(Code::InvalidArgument));
                }
                binding->controls = chord->controls;
            }
            else if(const auto *value = std::get_if<Types::Binding::CapturedValue>(&captured.source); value != nullptr)
            {
                if(auto *threshold = std::get_if<Types::Binding::Threshold>(&source); threshold != nullptr)
                {
                    threshold->control = value->control;
                    threshold->threshold.component = value->component;
                }
                else if(auto *mapping = std::get_if<Types::Binding::Value>(&source); mapping != nullptr)
                {
                    mapping->control = value->control;
                    mapping->sourceComponent = value->component;
                }
                else
                {
                    return Result<Types::Binding::Definition>::failure(failure(Code::InvalidArgument));
                }
            }
            else
            {
                return Result<Types::Binding::Definition>::failure(failure(Code::Unsupported));
            }

            return Result<Types::Binding::Definition>::success({
                .actionKey = session.actionKey,
                .source = std::move(source),
            });
        }

        [[nodiscard]] Result<void> releaseCaptureContext(Internal::BindingSessionState &session)
        {
            if(!session.captureContextActive)
            {
                return Result<void>::success();
            }
            if(session.processor == nullptr)
            {
                return Result<void>::failure(failure(Code::NotOpen));
            }

            const auto contextStatus = session.processor->setBindingCaptureActive(false);
            if(contextStatus.ok())
            {
                session.captureContextActive = false;
            }
            return contextStatus;
        }
    } // namespace

    BindingSession::BindingSession() noexcept = default;

    BindingSession::BindingSession(std::unique_ptr<Internal::BindingSessionState> state) noexcept
        : state_(std::move(state))
    {
    }

    BindingSession::BindingSession(BindingSession &&) noexcept = default;

    BindingSession &BindingSession::operator=(BindingSession &&other) noexcept
    {
        if(this != &other)
        {
            static_cast<void>(cancel());
            state_ = std::move(other.state_);
        }
        return *this;
    }

    BindingSession::~BindingSession()
    {
        static_cast<void>(cancel());
    }

    Result<BindingSession> BindingSession::createCaptureOnly(
        Processor &processor,
        const Input::Types::Frame &baseline,
        std::string_view actionKey,
        Types::Binding::CaptureOptions options)
    {
        if(actionKey.empty() || actionKey.contains('\0'))
        {
            return Result<BindingSession>::failure(failure(Code::InvalidArgument));
        }

        auto capture = BindingCapture::create(baseline, std::move(options));
        if(!capture.ok())
        {
            return Result<BindingSession>::failure(capture.status());
        }

        try
        {
            auto state = std::make_unique<Internal::BindingSessionState>();
            state->processor = &processor;
            state->capture = std::move(capture).value();
            state->actionKey = actionKey;

            const auto contextStatus = processor.setBindingCaptureActive(true);
            if(!contextStatus.ok())
            {
                return Result<BindingSession>::failure(contextStatus.status());
            }
            state->captureContextActive = true;
            return Result<BindingSession>::success(BindingSession{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<BindingSession>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<BindingSession> BindingSession::createCaptureOnly(
        Processor &processor,
        const Input::Types::Frame &baseline,
        std::string_view actionKey,
        Types::UpdateScope scope,
        Types::Binding::CaptureOptions options)
    {
        if(actionKey.empty() || actionKey.contains('\0'))
        {
            return Result<BindingSession>::failure(failure(Code::InvalidArgument));
        }

        auto capture = BindingCapture::create(baseline, scope, std::move(options));
        if(!capture.ok())
        {
            return Result<BindingSession>::failure(capture.status());
        }

        try
        {
            auto state = std::make_unique<Internal::BindingSessionState>();
            state->processor = &processor;
            state->capture = std::move(capture).value();
            state->actionKey = actionKey;

            const auto contextStatus = processor.setBindingCaptureActive(true);
            if(!contextStatus.ok())
            {
                return Result<BindingSession>::failure(contextStatus.status());
            }
            state->captureContextActive = true;
            return Result<BindingSession>::success(BindingSession{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<BindingSession>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<BindingSession> BindingSession::createAndBind(
        Processor &processor,
        const Input::Types::Frame &baseline,
        Types::Binding::Definition recipe,
        Types::Binding::CaptureOptions options,
        Types::Binding::EditMode mode)
    {
        if(mode != Types::Binding::EditMode::Replace && mode != Types::Binding::EditMode::Add)
        {
            return Result<BindingSession>::failure(failure(Code::InvalidArgument));
        }

        auto session = createCaptureOnly(processor, baseline, recipe.actionKey, std::move(options));
        if(!session.ok())
        {
            return session;
        }

        session.value().state_->automaticSource = std::move(recipe.source);
        session.value().state_->automaticEditMode = mode;
        return session;
    }

    Result<BindingSession> BindingSession::createAndBind(
        Processor &processor,
        const Input::Types::Frame &baseline,
        Types::Binding::Definition recipe,
        Types::UpdateScope scope,
        Types::Binding::CaptureOptions options,
        Types::Binding::EditMode mode)
    {
        if(mode != Types::Binding::EditMode::Replace && mode != Types::Binding::EditMode::Add)
        {
            return Result<BindingSession>::failure(failure(Code::InvalidArgument));
        }

        auto session = createCaptureOnly(processor, baseline, recipe.actionKey, scope, std::move(options));
        if(!session.ok())
        {
            return session;
        }

        session.value().state_->automaticSource = std::move(recipe.source);
        session.value().state_->automaticEditMode = mode;
        return session;
    }

    Result<Types::Binding::CaptureState> BindingSession::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed)
    {
        return updateImpl(frame, devices, elapsed, std::nullopt);
    }

    Result<Types::Binding::CaptureState> BindingSession::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        Types::UpdateScope scope)
    {
        return updateImpl(frame, devices, elapsed, scope);
    }

    Result<Types::Binding::CaptureState> BindingSession::updateImpl(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        std::optional<Types::UpdateScope> scope)
    {
        if(state_ == nullptr)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::NotOpen));
        }

        try
        {
            const auto captureStatus =
                scope.has_value() ? state_->capture.update(frame, devices, elapsed, *scope) : state_->capture.update(frame, devices, elapsed);
            if(!captureStatus.ok())
            {
                static_cast<void>(cancel());
                return Result<Types::Binding::CaptureState>::failure(captureStatus.status());
            }

            const Types::Binding::CaptureState captureState = captureStatus.value();
            if(captureState == Types::Binding::CaptureState::Captured && state_->automaticSource.has_value() && !state_->edit.has_value())
            {
                auto source = *state_->automaticSource;
                const auto editStatus = bindCaptured(std::move(source), state_->automaticEditMode);
                if(!editStatus.ok())
                {
                    return Result<Types::Binding::CaptureState>::failure(editStatus.status());
                }
            }
            else if(
                captureState == Types::Binding::CaptureState::LimitReached || captureState == Types::Binding::CaptureState::Interrupted ||
                captureState == Types::Binding::CaptureState::Cancelled || captureState == Types::Binding::CaptureState::TimedOut)
            {
                const auto contextStatus = releaseCaptureContext(*state_);
                if(!contextStatus.ok())
                {
                    return Result<Types::Binding::CaptureState>::failure(contextStatus.status());
                }
            }

            return Result<Types::Binding::CaptureState>::success(captureState);
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<Types::Binding::EditResult> BindingSession::bindCaptured(Types::Binding::Source source, Types::Binding::EditMode mode)
    {
        if(state_ == nullptr || state_->processor == nullptr)
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::NotOpen));
        }

        const Types::Binding::Captured *capturedControl = state_->capture.result();
        if(capturedControl == nullptr || state_->capture.state() != Types::Binding::CaptureState::Captured)
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::ResourceBusy));
        }

        try
        {
            auto definition = capturedDefinition(*state_, *capturedControl, std::move(source));
            if(!definition.ok())
            {
                return Result<Types::Binding::EditResult>::failure(definition.status());
            }

            auto edit = state_->processor->bind(std::move(definition).value(), mode);
            if(!edit.ok())
            {
                return edit;
            }
            state_->edit = edit.value();

            const auto contextStatus = releaseCaptureContext(*state_);
            if(!contextStatus.ok())
            {
                return Result<Types::Binding::EditResult>::failure(contextStatus.status());
            }
            return edit;
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<void> BindingSession::cancel() noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::success();
        }

        state_->capture.cancel();
        return releaseCaptureContext(*state_);
    }

    const Types::Binding::Captured *BindingSession::captured() const noexcept
    {
        return state_ == nullptr ? nullptr : state_->capture.result();
    }

    Types::Binding::CaptureState BindingSession::state() const noexcept
    {
        return state_ == nullptr ? Types::Binding::CaptureState::Waiting : state_->capture.state();
    }

    std::optional<Types::Binding::EditResult> BindingSession::takeEdit() noexcept
    {
        if(state_ == nullptr)
        {
            return std::nullopt;
        }
        return std::exchange(state_->edit, std::nullopt);
    }
} // namespace GameWIP::Action
