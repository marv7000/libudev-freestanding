project('libudev-freestanding', 'c', version: '259', meson_version: '>=1.1')

conf_data = configuration_data()
conf_data.set_quoted('DEFAULT_CONFIG_DIR', get_option('devices-dir'))

configure_file(
    input: 'config.h.in',
    output: 'config.h',
    configuration: conf_data,
)

libudev = library(
    'libudev',
    'udev_list.c',
    'udev_config.c',
    'udev.c',
    'udev_device.c',
    'udev_enumerate.c',
    'udev_hwdb.c',
    'udev_monitor.c',
    'udev_queue.c',
    'udev_util.c',
    install: true,
    name_prefix: '',
)

install_headers('libudev.h')

cc = meson.get_compiler('c')
cc.has_header('sys/sysmacros.h', required: true)

pkgconfig = import('pkgconfig')
pkgconfig.generate(
    libudev,
    description: 'Library to access udev device information',
)
