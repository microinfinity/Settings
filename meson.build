project('settings', ['cpp', 'c'],
  version : '0.1.0',
  default_options : [
    'cpp_std=c++20',
    'c_std=c11',
    'warning_level=2',
    'optimization=2',
  ]
)

cpp = meson.get_compiler('cpp')

# 1. Core Graphics & Native OS Backend Dependencies (Nisaba)
nisaba_dep = dependency('nisaba', required : true)
backend_os_lib = cpp.find_library('nisaba_backend_os', required : true)

# 2. System, Windowing, Audio, and GPU Dependencies
gl_dep = dependency('gl', required : false)
glew_dep = dependency('glew', required : false)
threads_dep = dependency('threads', required : true)
dbus_dep = dependency('dbus-1', required : true)
wayland_client_dep = dependency('wayland-client', required : true)
pulse_dep = dependency('libpulse', required : true)
dl_dep = cpp.find_library('dl', required : false)
m_dep = cpp.find_library('m', required : false)

# 3. Source Files & Protocols
settings_sources = files(
  'src/main.cpp',
  'src/settings_app.cpp',
  'src/global_menu_exporter.cpp',
  'src/csd_frame.cpp',
  'src/embedded_font.cpp',

  # Settings Views
  'src/views/accounts_view.cpp',
  'src/views/wifi_view.cpp',
  'src/views/bluetooth_view.cpp',
  'src/views/ethernet_view.cpp',
  'src/views/network_views.cpp',
  'src/views/display_view.cpp',
  'src/views/obsidian_view.cpp',
  'src/views/capture_view.cpp',
  'src/views/windows_view.cpp',
  'src/views/effects_view.cpp',
  'src/views/sound_view.cpp',
  'src/views/mouse_view.cpp',
  'src/views/keyboard_view.cpp',
  'src/views/compositor_collections_views.cpp',
  'src/views/general_views.cpp',
  'src/views/system_region_view.cpp',
  'src/views/system_view.cpp',
  'src/views/power_view.cpp',

  # System Backend Services
  'src/services/asgard_config_service.cpp',
  'src/services/config_service.cpp',
  'src/services/network_service.cpp',
  'src/services/bluetooth_service.cpp',
  'src/services/audio_service.cpp',
  'src/services/brightness_service.cpp',
  'src/services/power_service.cpp',
  'src/services/system_prefs_service.cpp',
  'src/services/system_service.cpp',
  'src/services/output_manager_service.cpp',

  # Wayland Output Management Protocol
  'protocols/wlr-output-management-unstable-v1-protocol.c',
)

settings_inc = include_directories('include', 'protocols')

settings_cpp_args = [
  '-DNISABA_HAS_BACKEND_OS=1',
  '-D_USE_MATH_DEFINES',
]

settings_deps = [
  nisaba_dep,
  backend_os_lib,
  dbus_dep,
  wayland_client_dep,
  pulse_dep,
  threads_dep,
]

if gl_dep.found()
  settings_deps += gl_dep
endif

if glew_dep.found()
  settings_deps += glew_dep
  settings_cpp_args += '-DNISABA_GLEW=1'
endif

if dl_dep.found()
  settings_deps += dl_dep
endif

if m_dep.found()
  settings_deps += m_dep
endif

executable('settings',
  settings_sources,
  include_directories : settings_inc,
  cpp_args : settings_cpp_args,
  dependencies : settings_deps,
  install : true,
)

install_data('settings.desktop',
  install_dir : get_option('datadir') / 'applications',
)

install_data('icon/application-default-icon.svg',
  rename : 'settings.svg',
  install_dir : get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
)

summary({
  'Version'        : meson.project_version(),
  'Nisaba'         : nisaba_dep.found(),
  'Backend OS'     : backend_os_lib.found(),
  'D-Bus'          : dbus_dep.found(),
  'Wayland Client' : wayland_client_dep.found(),
  'PulseAudio'     : pulse_dep.found(),
  'OpenGL'         : gl_dep.found(),
  'GLEW'           : glew_dep.found(),
}, section : 'Obsidian Settings Dependencies', bool_yn : true)
