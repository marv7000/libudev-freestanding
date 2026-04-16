project('libudev-freestanding', 'c', version: '259')

libudev = library(
    'libudev',
    'udev_list.c',
    'sysdeps' / target_machine.system() + '.c',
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

pkgconfig = import('pkgconfig')
pkgconfig.generate(
    libudev,
    description: 'Library to access udev device information',
)
