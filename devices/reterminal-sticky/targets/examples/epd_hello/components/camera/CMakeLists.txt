idf_component_register(
    SRCS
        "BleCamera.cpp"
        "Camera.cpp"
        "CameraList.cpp"
        "Control.cpp"
        "portable/CameraRecords.cpp"
        "portable/CameraRegistry.cpp"
        "portable/CandidateLabel.cpp"
        "portable/ConnectionMachine.cpp"
        "portable/FinderSignal.cpp"
        "portable/PasskeyPrompt.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp-nimble-cpp bt nvs_flash esp_timer geo
)
