# Shared library: the vendor-neutral AVlabs CAN backend interface plus every
# implementation of it (PeakBackend, VectorBackend today; more vendors slot
# in here as CanBackendRegistry.cpp grows to reference them).
add_library(cantrip_common STATIC
    AVlabsCanBackend.h
    CanBackendRegistry.cpp
    CanBitTiming.h
    CanBitTiming.cpp
    GatewayRouter.h
    IsoTp.h
    IsoTp.cpp
    SimulatedEcu.h
    SimulatedEcu.cpp
    Uds.h
    Uds.cpp
    GatewayRouter.cpp
    PcapCapture.h
    PcapCapture.cpp
    PeakBackend.h
    PeakBackend.cpp
    SamtecBackend.h
    SamtecBackend.cpp
    SamtecProtocol.h
    SamtecProtocol.cpp
    VectorBackend.h
    VectorBackend.cpp
)

target_include_directories(cantrip_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# SamtecBackend talks to the HS+ over WinUSB, which ships with Windows.
target_link_libraries(cantrip_common PUBLIC setupapi winusb)
cantrip_target_options(cantrip_common)
