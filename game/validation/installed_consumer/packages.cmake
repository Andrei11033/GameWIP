# Shared installed-consumer package matrix; header allowlists remain independent.
function(gamewip_consumer_packages output input_desktop input_extensions win32_support)
    set(packages
        Status
        Unicode
        UnicodeStrings
        HID
        HIDDevice
        IO
        FileSystem
        Terminal
        Desktop
        Input
        Action
        WindowManager
        Logger
        Assert
        TestSupport
    )
    if(input_desktop)
        list(APPEND packages InputDesktop)
    endif()
    if(input_extensions)
        list(APPEND packages InputDualSense InputDigitizer InputHidControls)
    endif()
    if(win32_support)
        list(APPEND packages Win32Support)
    endif()
    set("${output}" "${packages}" PARENT_SCOPE)
endfunction()
