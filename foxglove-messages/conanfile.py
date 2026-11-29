from conan import ConanFile
from conan.tools.build import check_min_cppstd
from conan.tools.cmake import CMakeDeps, CMakeToolchain, cmake_layout


class FoxgloveMessagesConan(ConanFile):
    """Dependency-management recipe for the foxglove-messages CMake project.

    This recipe is intentionally a consumer/developer recipe: it resolves the
    third-party packages and generates the CMakeDeps/CMakeToolchain files used
    by the CMake build. Creating a redistributable Conan package (``conan
    create``) would require component-level package_info() mapping and is left
    as a follow-up; the supported install path is ``cmake --install`` plus the
    exported ``foxglove_messagesConfig.cmake``.
    """

    name = "foxglove_messages"
    version = "0.1.0"
    description = "Foxglove message types with Protobuf/FlatBuffers/ROS 1/ROS 2 MCAP encodings"
    license = "MIT"
    settings = "os", "arch", "compiler", "build_type"

    options = {
        "with_flatbuffers": [True, False],
        "with_ros1": [True, False],
        "with_ros2": [True, False],
    }
    default_options = {
        "with_flatbuffers": False,
        "with_ros1": False,
        "with_ros2": False,
    }

    # Conan 2 refuses to run a generator twice if it is both listed here and
    # instantiated in generate(). generate() is the single source of truth
    # because it is the only place where the Conan options can be mapped onto
    # CMake cache variables. It still runs CMakeDeps and CMakeToolchain.
    #
    # generators = "CMakeDeps", "CMakeToolchain"

    def layout(self):
        cmake_layout(self)

    def validate(self):
        # mcap/2.1.1 requires C++17 and Conan's auto-detected profile on some
        # Windows machines still says cppstd=14. Fail with a clear message
        # instead of the confusing mcap "invalid package" error.
        # Fix: conan install ... -s compiler.cppstd=17
        # (or update the default profile once).
        check_min_cppstd(self, 17)

    def requirements(self):
        # Pinned versions. TODO: bump together with conan.lock after checking
        # Conan Center availability and ABI compatibility.
        self.requires("protobuf/3.21.12")
        self.requires("mcap/2.1.1")  # header-only; MCAP_IMPLEMENTATION is in the adapter TU

        if self.options.with_flatbuffers:
            # Runtime library for the FlatBuffers encoding path. flatc is NOT a
            # requires: all generation is done offline and checked in under
            # generated/. If a future build step truly needs flatc, use
            # tool_requires("flatbuffers/<version>") instead of requires.
            self.requires("flatbuffers/25.9.23")

        # with_ros1 / with_ros2 intentionally add no Conan package:
        # ROS 1 serialization and ROS 2 CDR serialization are implemented
        # in-library and must not pull in a ROS runtime.

    def generate(self):
        # CMakeDeps must run before CMakeToolchain so the generated toolchain
        # can reference the package configs.
        CMakeDeps(self).generate()

        tc = CMakeToolchain(self)
        # Keep the CMake cache variables exactly aligned with the Conan options.
        # Without this, `conan install -o with_flatbuffers=True` would still
        # configure a CMake build with FOXGLOVE_MESSAGES_WITH_FLATBUFFERS=OFF.
        tc.cache_variables["FOXGLOVE_MESSAGES_WITH_FLATBUFFERS"] = (
            "ON" if self.options.with_flatbuffers else "OFF"
        )
        tc.cache_variables["FOXGLOVE_MESSAGES_WITH_ROS1"] = (
            "ON" if self.options.with_ros1 else "OFF"
        )
        tc.cache_variables["FOXGLOVE_MESSAGES_WITH_ROS2"] = (
            "ON" if self.options.with_ros2 else "OFF"
        )
        tc.generate()
