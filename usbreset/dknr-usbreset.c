/*
 * dknr-usbreset: reset the USB device behind a serial port, like unplugging it.
 *
 * Usage: dknr-usbreset /dev/ttyUSB0
 *
 * Installed setuid root in the image, it only resets the USB device that holds
 * a serial port the caller can already open. The container needs /dev/bus/usb
 * (see docker-compose.yaml), else it fails without harm.
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>

static int read_int(const char *dir, const char *name)
{
    char file[PATH_MAX + 16];
    int value = -1;
    snprintf(file, sizeof file, "%s/%s", dir, name);
    FILE *f = fopen(file, "r");
    if (f) {
        if (fscanf(f, "%d", &value) != 1) {
            value = -1;
        }
        fclose(f);
    }

    return value;
}

int main(int argc, char **argv)
{
    struct stat st;
    char link[64], path[PATH_MAX], node[64];
    int bus = -1, dev = -1;

    if (argc != 2) {
        fprintf(stderr, "usage: %s /dev/ttyUSBx\n", argv[0]);
        return 2;
    }
    if (stat(argv[1], &st) != 0 || !S_ISCHR(st.st_mode)) {
        fprintf(stderr, "%s: not a serial port\n", argv[1]);
        return 2;
    }
    /* access() checks the real user, not root */
    if (access(argv[1], R_OK | W_OK) != 0) {
        fprintf(stderr, "%s: no access\n", argv[1]);
        return 2;
    }

    /* Find the USB device directory (the one with busnum) above the tty in sysfs */
    snprintf(link, sizeof link, "/sys/dev/char/%u:%u", major(st.st_rdev), minor(st.st_rdev));
    if (!realpath(link, path)) {
        fprintf(stderr, "%s: %s\n", link, strerror(errno));
        return 3;
    }
    while (strlen(path) > 1) {
        bus = read_int(path, "busnum");
        if (bus >= 0) {
            dev = read_int(path, "devnum");
            break;
        }
        char *slash = strrchr(path, '/');
        if (!slash) {
            break;
        }
        *slash = '\0';
    }
    if (bus < 0 || dev < 0) {
        fprintf(stderr, "%s: no USB device found\n", argv[1]);
        return 3;
    }

    snprintf(node, sizeof node, "/dev/bus/usb/%03d/%03d", bus, dev);
    int fd = open(node, O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "%s: %s (is /dev/bus/usb shared with the container?)\n", node, strerror(errno));
        return 4;
    }
    if (ioctl(fd, USBDEVFS_RESET, 0) < 0) {
        fprintf(stderr, "%s: reset failed, %s\n", node, strerror(errno));
        close(fd);
        return 5;
    }
    close(fd);
    printf("%s: USB device reset\n", node);

    return 0;
}
