# What is to be seen while the computer starts. It only draws on the graphics cards of
# Linux, and is copied to where the kernel begins, hence with as few libraries as possible.
# The preview in the Control Panel draws them, too.
add_library(BootScenes STATIC Pictures.cpp Scene.cpp)
target_include_directories(BootScenes PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(BootScreenDrm REQUIRED IMPORTED_TARGET libdrm)
    pkg_check_modules(BootScreenFonts REQUIRED IMPORTED_TARGET freetype2)
    add_executable(BootScreen Main.cpp Outputs.cpp)
    target_link_libraries(BootScreen PRIVATE BootScenes LibVitreCore PkgConfig::BootScreenDrm)
    target_link_options(BootScreen PRIVATE -static-libstdc++ -static-libgcc)
    add_executable(MakeBootScreen Make.cpp)
    target_link_libraries(MakeBootScreen PRIVATE BootScenes LibVitreCore LibVitreImport PkgConfig::BootScreenFonts)
    install(TARGETS BootScreen MakeBootScreen RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")

    # Each system makes the initramfs with another program. They do nothing until
    # SetUpLogin turns the boot screen on.
    set(VITRE_UNITS "${CMAKE_INSTALL_PREFIX}/lib/systemd/system")
    function(install_boot_file name directory file)
        configure_file("${name}.in" "${name}" @ONLY)
        install(${ARGN} "${CMAKE_CURRENT_BINARY_DIR}/${name}" DESTINATION "${CMAKE_INSTALL_PREFIX}/${directory}" RENAME "${file}")
    endfunction()
    install_boot_file(vitre32-boot-screen.service lib/systemd/system vitre32-boot-screen.service FILES)
    foreach(unit emergency rescue)
        install_boot_file(console.conf "lib/systemd/system/${unit}.service.d" vitre32.conf FILES)
    endforeach()
    install_boot_file(initramfs/mkinitcpio-install lib/initcpio/install vitre32 FILES)
    install_boot_file(initramfs/mkinitcpio-hook lib/initcpio/hooks vitre32 FILES)
    install_boot_file(initramfs/dracut-module lib/dracut/modules.d/90vitre32 module-setup.sh PROGRAMS)
    install_boot_file(initramfs/initramfs-tools-hook share/initramfs-tools/hooks vitre32 PROGRAMS)
    install_boot_file(initramfs/initramfs-tools-script share/initramfs-tools/scripts/init-premount vitre32 PROGRAMS)
endif()
