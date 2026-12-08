/* The Goodix panel covers the lower half of melonDS's virtual 256x384 frame. */
#include <limits.h>

static struct
{
   int fd, x, y;
   struct input_absinfo x_range, y_range;
   bool checked, down, trace;
} rgds_touch = {.fd = -1};

static void rgds_touch_close(void)
{
   if (rgds_touch.fd >= 0)
      close(rgds_touch.fd);
   rgds_touch.fd = -1;
   rgds_touch.checked = false;
   rgds_touch.down = false;
}

static bool rgds_touch_open(void)
{
   const char *name = getenv("PLUMOS_RGDS_DS_TOUCH");
   rgds_touch.checked = true;
   if (!name || !*name)
      return false;
   rgds_touch.trace = getenv("PLUMOS_RGDS_DS_TOUCH_TRACE") != NULL;
   rgds_touch.fd = open(name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
   if (rgds_touch.fd < 0)
      return false;
   if (ioctl(rgds_touch.fd, EVIOCGABS(ABS_X), &rgds_touch.x_range) ||
       ioctl(rgds_touch.fd, EVIOCGABS(ABS_Y), &rgds_touch.y_range))
   {
      close(rgds_touch.fd);
      rgds_touch.fd = -1;
      return false;
   }
   rgds_touch.x = rgds_touch.x_range.value;
   rgds_touch.y = rgds_touch.y_range.value;
   RARCH_LOG("[RGDS] Lower LCD touch at %s X=%d..%d Y=%d..%d.\n", name,
         rgds_touch.x_range.minimum, rgds_touch.x_range.maximum,
         rgds_touch.y_range.minimum, rgds_touch.y_range.maximum);
   return true;
}

static int rgds_touch_scale(int value, const struct input_absinfo *range, int max)
{
   if (range->maximum <= range->minimum || value <= range->minimum)
      return 0;
   if (value >= range->maximum)
      return max;
   return (int)(((long long)value - range->minimum) * max /
         (range->maximum - range->minimum));
}

static bool rgds_touch_state(unsigned port, unsigned device, unsigned idx,
      unsigned id, int16_t *value)
{
   struct input_event event;
   if (port || device != RETRO_DEVICE_POINTER)
      return false;
   if (!rgds_touch.checked)
      rgds_touch_open();
   if (rgds_touch.fd < 0)
      return false;
   while (read(rgds_touch.fd, &event, sizeof(event)) == sizeof(event))
   {
      if (event.type == EV_ABS)
      {
         if (event.code == ABS_X)
            rgds_touch.x = event.value;
         else if (event.code == ABS_Y)
            rgds_touch.y = event.value;
      }
      else if (event.type == EV_KEY && event.code == BTN_TOUCH)
         rgds_touch.down = event.value != 0;
      else if (event.type == EV_SYN && event.code == SYN_DROPPED)
         rgds_touch.down = false;
      if (rgds_touch.trace && event.type == EV_SYN && event.code == SYN_REPORT)
         RARCH_LOG("[RGDS] Touch x=%d y=%d pressed=%d.\n",
               rgds_touch_scale(rgds_touch.x, &rgds_touch.x_range, 255),
               rgds_touch_scale(rgds_touch.y, &rgds_touch.y_range, 191),
               rgds_touch.down);
   }
   *value = 0;
   if (idx)
      return true;
   switch (id)
   {
      case RETRO_DEVICE_ID_POINTER_X:
         *value = rgds_touch_scale(rgds_touch.x, &rgds_touch.x_range, 65534) - INT16_MAX;
         break;
      case RETRO_DEVICE_ID_POINTER_Y:
         *value = rgds_touch_scale(rgds_touch.y, &rgds_touch.y_range, 32766);
         break;
      case RETRO_DEVICE_ID_POINTER_PRESSED:
      case RETRO_DEVICE_ID_POINTER_COUNT:
         *value = rgds_touch.down;
         break;
   }
   return true;
}
