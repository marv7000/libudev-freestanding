project('libudev-freestanding', 'c', version: '259')

libudev = library(
    'libudev',
    'sysdeps' / target_machine.system() + '.c',
    'udev_device.c',
    'udev_enumerate.c',
    'udev_hwdb.c',
    'udev_monitor.c',
    'udev_queue.c',
    'udev_util.c',
    'udev.c',
    install: true,
    name_prefix: '',
)

install_headers('udev.h')

pkgconfig = import('pkgconfig')
pkgconfig.generate(
    libudev,
    description: 'Library to access udev device information',
)
