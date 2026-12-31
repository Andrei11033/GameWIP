# Compiles every installed public header through its owning target.

function(gamewip_add_public_header_check name source)
    if(NOT ARGN)
        message(FATAL_ERROR "gamewip_add_public_header_check requires at least one owning target.")
    endif()
    add_library("GameWIPPublicHeaderCheck${name}" OBJECT "${source}")
    target_compile_features("GameWIPPublicHeaderCheck${name}" PRIVATE cxx_std_23)
    target_link_libraries("GameWIPPublicHeaderCheck${name}" PRIVATE ${ARGN})
endfunction()

# ------------------------------------------------------------
# Foundation
# ------------------------------------------------------------

gamewip_add_public_header_check(BaseCheckedArithmetic base_checked_arithmetic_header.cpp GameWIP::Base)
gamewip_add_public_header_check(Status status_status_header.cpp GameWIP::Status)
gamewip_add_public_header_check(StatusResult status_result_header.cpp GameWIP::Status)
gamewip_add_public_header_check(StatusFormat status_format_header.cpp GameWIP::Status)

# ------------------------------------------------------------
# Unicode and IO
# ------------------------------------------------------------

gamewip_add_public_header_check(Unicode unicode_header.cpp GameWIP::Unicode)
gamewip_add_public_header_check(UnicodeStrings unicode_strings_header.cpp GameWIP::UnicodeStrings)
if(WIN32)
    gamewip_add_public_header_check(Win32Support win32_support_unicode_header.cpp GameWIP::Win32Support)
    gamewip_add_public_header_check(Win32SupportHandle win32_support_handle_header.cpp GameWIP::Win32Support)
endif()
gamewip_add_public_header_check(IO io_header.cpp GameWIP::IO)
gamewip_add_public_header_check(IOStream io_stream_header.cpp GameWIP::IO)
gamewip_add_public_header_check(IOMemory io_memory_header.cpp GameWIP::IO)
gamewip_add_public_header_check(IOTransfer io_transfer_header.cpp GameWIP::IO)

# ------------------------------------------------------------
# HID
# ------------------------------------------------------------

gamewip_add_public_header_check(HIDBuilder hid_builder_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDDescriptor hid_descriptor_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HID hid_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDReport hid_report_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDTypes hid_types_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDUsage hid_usage_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDVersion hid_version_header.cpp GameWIP::HID)
gamewip_add_public_header_check(HIDDevice hid_device_header.cpp GameWIP::HIDDevice)
if(WIN32)
    gamewip_add_public_header_check(HIDWin32RawInputDecoder hid_win32_raw_input_decoder_header.cpp GameWIP::HIDDevice)
endif()

# ------------------------------------------------------------
# FileSystem
# ------------------------------------------------------------

gamewip_add_public_header_check(FileSystem filesystem_header.cpp GameWIP::FileSystem)
gamewip_add_public_header_check(FileSystemPath filesystem_path_header.cpp GameWIP::FileSystem)
gamewip_add_public_header_check(FileSystemEntry filesystem_entry_header.cpp GameWIP::FileSystem)
gamewip_add_public_header_check(FileSystemFile filesystem_file_header.cpp GameWIP::FileSystem)
gamewip_add_public_header_check(FileSystemFileTypes filesystem_file_types_header.cpp GameWIP::FileSystem)
gamewip_add_public_header_check(FileSystemDirectory filesystem_directory_header.cpp GameWIP::FileSystem)

# ------------------------------------------------------------
# Terminal
# ------------------------------------------------------------

gamewip_add_public_header_check(Terminal terminal_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalTypes terminal_types_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalInput terminal_input_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalOutput terminal_output_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalOutputTypes terminal_output_types_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalSession terminal_session_header.cpp GameWIP::Terminal)
gamewip_add_public_header_check(TerminalStyle terminal_style_header.cpp GameWIP::Terminal)

# ------------------------------------------------------------
# Desktop
# ------------------------------------------------------------

gamewip_add_public_header_check(DesktopTypes desktop_types_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopIconTypes desktop_icon_types_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibility desktop_accessibility_header.cpp GameWIP::Desktop)

# Focused accessibility headers
gamewip_add_public_header_check(DesktopAccessibilityActions desktop_accessibility_actions_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityCollections desktop_accessibility_collections_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityFacade desktop_accessibility_facade_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityGeometry desktop_accessibility_geometry_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityIdentity desktop_accessibility_identity_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityRelations desktop_accessibility_relations_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilitySnapshot desktop_accessibility_snapshot_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilitySnapshotTypes desktop_accessibility_snapshot_types_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityText desktop_accessibility_text_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopAccessibilityTypes desktop_accessibility_types_header.cpp GameWIP::Desktop)

gamewip_add_public_header_check(DesktopClipboard desktop_clipboard_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDataTransfer desktop_data_transfer_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDragDrop desktop_drag_drop_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopChildSurface desktop_child_surface_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopCursor desktop_cursor_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDescription desktop_description_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDialogs desktop_dialogs_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopEvents desktop_events_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDisplay desktop_display_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopDisplayInfo desktop_display_info_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopWindow desktop_window_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopRenderer desktop_renderer_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShell desktop_shell_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellTypes desktop_shell_types_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellTaskbar desktop_shell_taskbar_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellTray desktop_shell_tray_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellNotifications desktop_shell_notifications_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellJumpLists desktop_shell_jump_lists_header.cpp GameWIP::Desktop)
gamewip_add_public_header_check(DesktopShellRegistration desktop_shell_registration_header.cpp GameWIP::Desktop)

# ------------------------------------------------------------
# Input
# ------------------------------------------------------------

gamewip_add_public_header_check(InputDecoder input_decoder_header.cpp GameWIP::Input)
gamewip_add_public_header_check(Input input_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputTypes input_types_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputValue input_value_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputStandard input_standard_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputFrame input_frame_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputQuery input_query_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputSystem input_system_header.cpp GameWIP::Input)
gamewip_add_public_header_check(InputSynthetic input_synthetic_header.cpp GameWIP::Input)

if(TARGET GameWIP::InputDesktop)
    gamewip_add_public_header_check(InputDesktopAttachment input_desktop_attachment_header.cpp GameWIP::InputDesktop)
endif()

if(GAMEWIP_BUILD_INPUT_EXTENSIONS)
    gamewip_add_public_header_check(InputDualSense dualsense_decoder_header.cpp GameWIP::InputDualSense)
    gamewip_add_public_header_check(InputDigitizer digitizer_decoder_header.cpp GameWIP::InputDigitizer)
    gamewip_add_public_header_check(InputHidControls hid_controls_decoder_header.cpp GameWIP::InputHidControls)
endif()

# ------------------------------------------------------------
# Logger
# ------------------------------------------------------------

gamewip_add_public_header_check(LoggerTypes logger_types_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerConfig logger_config_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(Logger logger_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerRecord logger_record_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerMessageFormat logger_message_format_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerLogging logger_logging_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerReports logger_reports_header.cpp GameWIP::Logger)
gamewip_add_public_header_check(LoggerMacros logger_macros_header.cpp GameWIP::Logger)

# ------------------------------------------------------------
# Assert
# ------------------------------------------------------------

gamewip_add_public_header_check(Assert assert_header.cpp GameWIP::Assert)

# ------------------------------------------------------------
# TestSupport
# ------------------------------------------------------------

gamewip_add_public_header_check(TestSupportTypes test_support_types_header.cpp GameWIP::TestSupport)
gamewip_add_public_header_check(TestSupportReporting test_support_reporting_header.cpp GameWIP::TestSupport)
gamewip_add_public_header_check(TestSupportFiles test_support_files_header.cpp GameWIP::TestSupport)
gamewip_add_public_header_check(TestSupportProcess test_support_process_header.cpp GameWIP::TestSupport)
gamewip_add_public_header_check(TestSupportStress test_support_stress_header.cpp GameWIP::TestSupport)
gamewip_add_public_header_check(TestSupport test_support_header.cpp GameWIP::TestSupport)

add_subdirectory(platform)
