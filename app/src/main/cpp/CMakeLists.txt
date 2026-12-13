cmake_minimum_required(VERSION 3.22.1)
project(vcamstack CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Viewfinder mode's frame stacking (capturer/ViewfinderStacker.kt). -O3 comes after the build
# type's flags, so debug builds are fast enough to take a photo too. samsung_probe.cpp is the
# Samsung libraries test in the settings (util/SamsungLibProbe.kt). samengine2.cpp finishes
# Gece/PhotoFoto photos (com.vcam.photon.SamEngine2, PhotonEngine.beforeEncode).
add_library(vcamstack SHARED vstack.cpp vstack_jni.cpp samsung_probe.cpp
        samengine2.cpp samengine2_jni.cpp
        ../../../../engine/phoneepp/phoneepp.cpp
        ../../../../engine/phoneepp/android/phoneepp_jni.cpp)
find_package(Threads REQUIRED)
target_include_directories(vcamstack PRIVATE ../../../../engine/phoneepp)
target_compile_options(vcamstack PRIVATE -O3 -Wall -Wextra -fvisibility=hidden)
target_link_libraries(vcamstack PRIVATE log dl Threads::Threads)
target_link_options(vcamstack PRIVATE -Wl,--gc-sections)
