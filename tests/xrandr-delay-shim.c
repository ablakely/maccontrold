#define _POSIX_C_SOURCE 200809L

#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

XRRScreenResources *XRRGetScreenResourcesCurrent(Display *display,
                                                  Window window)
{
    static XRRScreenResources *(*real_call)(Display *, Window);
    if (!real_call)
        real_call = dlsym(RTLD_NEXT, "XRRGetScreenResourcesCurrent");
    if (!real_call)
        return NULL;

    const char *marker = getenv("MACCONTROL_XRANDR_DELAY_MARKER");
    if (marker && marker[0]) {
        FILE *file = fopen(marker, "w");
        if (file) fclose(file);
        struct timespec delay = {.tv_sec = 1, .tv_nsec = 0};
        nanosleep(&delay, NULL);
    }
    return real_call(display, window);
}
