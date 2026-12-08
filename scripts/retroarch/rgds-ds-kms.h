/* RGDS LCD scanout for the 256x384 software frame from melonDS.
 * Included in drm_gfx.c after its dumb framebuffer allocator. */
enum rgds_plane_property
{
   RGDS_FB, RGDS_CRTC, RGDS_SRC_X, RGDS_SRC_Y, RGDS_SRC_W, RGDS_SRC_H,
   RGDS_CRTC_X, RGDS_CRTC_Y, RGDS_CRTC_W, RGDS_CRTC_H, RGDS_PROP_COUNT
};

struct rgds_panel
{
   uint32_t crtc, plane;
   unsigned width, height;
   uint32_t property[RGDS_PROP_COUNT];
};

struct rgds_dual
{
   struct rgds_panel panels[2];
   struct modeset_buf pages[2];
   unsigned index;
   bool attempted, enabled, visible, presented;
};

static bool rgds_panel_plane(struct rgds_panel *out, uint32_t claimed)
{
   static const char *const names[] = {
      "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H",
      "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H"
   };
   drmModePlaneRes *planes = drmModeGetPlaneResources(drm.fd);
   unsigned bit = 0;
   unsigned i, j;
   bool found = false;

   if (!planes)
      return false;
   for (i = 0; i < (unsigned)drm.resources->count_crtcs && i < 32; i++)
      if (drm.resources->crtcs[i] == out->crtc)
         bit = 1U << i;

   for (i = 0; i < planes->count_planes && !found; i++)
   {
      drmModePlane *plane = drmModeGetPlane(drm.fd, planes->planes[i]);
      drmModeObjectProperties *props;
      unsigned matched = 0;

      if (!plane)
         continue;
      if (!(plane->possible_crtcs & bit) || plane->plane_id == claimed ||
          (plane->crtc_id && plane->crtc_id != out->crtc) ||
          drm_plane_type(plane) != DRM_PLANE_TYPE_OVERLAY)
      {
         drmModeFreePlane(plane);
         continue;
      }

      for (j = 0; j < plane->count_formats; j++)
         if (plane->formats[j] == DRM_FORMAT_XRGB8888)
            break;
      if (j == plane->count_formats)
      {
         drmModeFreePlane(plane);
         continue;
      }

      props = drmModeObjectGetProperties(drm.fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
      if (props)
      {
         for (j = 0; j < props->count_props; j++)
         {
            unsigned k;
            drmModePropertyRes *p = drmModeGetProperty(drm.fd, props->props[j]);
            if (!p)
               continue;
            for (k = 0; k < RGDS_PROP_COUNT; k++)
               if (!strcmp(p->name, names[k]))
               {
                  out->property[k] = p->prop_id;
                  matched++;
                  break;
               }
            drmModeFreeProperty(p);
         }
         drmModeFreeObjectProperties(props);
      }
      if (matched == RGDS_PROP_COUNT)
      {
         out->plane = plane->plane_id;
         found = true;
      }
      drmModeFreePlane(plane);
   }
   drmModeFreePlaneResources(planes);
   return found;
}

static void rgds_dual_free_page(struct modeset_buf *page)
{
   struct drm_mode_destroy_dumb request = {0};
   if (page->map && page->map != MAP_FAILED)
      munmap(page->map, page->size);
   if (page->fb_id)
      drmModeRmFB(drm.fd, page->fb_id);
   if (page->handle)
   {
      request.handle = page->handle;
      drmIoctl(drm.fd, DRM_IOCTL_MODE_DESTROY_DUMB, &request);
   }
   memset(page, 0, sizeof(*page));
}

static bool rgds_dual_open(struct rgds_dual *d)
{
   const char *flag = getenv("PLUMOS_RGDS_DS_PANELS");
   unsigned i;

   d->attempted = true;
   if (!flag || strcmp(flag, "1"))
      return false;

   for (i = 0; i < (unsigned)drm.resources->count_connectors; i++)
   {
      drmModeConnector *connector = drmModeGetConnector(drm.fd, drm.resources->connectors[i]);
      if (!connector)
         continue;
      if (connector->connection == DRM_MODE_CONNECTED &&
          connector->connector_type == DRM_MODE_CONNECTOR_DSI &&
          connector->connector_type_id >= 1 && connector->connector_type_id <= 2)
      {
         drmModeEncoder *encoder = drmModeGetEncoder(drm.fd, connector->encoder_id);
         if (encoder)
         {
            drmModeCrtc *crtc = drmModeGetCrtc(drm.fd, encoder->crtc_id);
            if (crtc && crtc->mode_valid)
            {
               struct rgds_panel *p = &d->panels[connector->connector_type_id - 1];
               p->crtc = crtc->crtc_id;
               p->width = crtc->mode.hdisplay;
               p->height = crtc->mode.vdisplay;
            }
            if (crtc)
               drmModeFreeCrtc(crtc);
            drmModeFreeEncoder(encoder);
         }
      }
      drmModeFreeConnector(connector);
   }

   if (!d->panels[0].crtc || !d->panels[1].crtc ||
       d->panels[0].crtc == d->panels[1].crtc ||
       !rgds_panel_plane(&d->panels[0], 0) ||
       !rgds_panel_plane(&d->panels[1], d->panels[0].plane))
      return false;

   for (i = 0; i < 2; i++)
   {
      d->pages[i].width = 256;
      d->pages[i].height = 384;
      if (modeset_create_dumbfb(drm.fd, &d->pages[i], 4, DRM_FORMAT_XRGB8888))
      {
         rgds_dual_free_page(&d->pages[0]);
         rgds_dual_free_page(&d->pages[1]);
         return false;
      }
   }
   d->enabled = true;
   RARCH_LOG("[RGDS] DS dual KMS: DSI-1 CRTC %u plane %u, DSI-2 CRTC %u plane %u.\n",
         d->panels[0].crtc, d->panels[0].plane, d->panels[1].crtc, d->panels[1].plane);
   return true;
}

static bool rgds_dual_commit(struct rgds_dual *d, uint32_t fb)
{
   drmModeAtomicReq *request = drmModeAtomicAlloc();
   unsigned i, j;
   bool ok = request != NULL;

   for (i = 0; ok && i < 2; i++)
   {
      struct rgds_panel *p = &d->panels[i];
      const uint32_t values[] = { fb, fb ? p->crtc : 0, 0, (i * 192U) << 16,
         256U << 16, 192U << 16, 0, 0, p->width, p->height };
      for (j = 0; j < (fb ? RGDS_PROP_COUNT : 2); j++)
         if (drmModeAtomicAddProperty(request, p->plane, p->property[j], values[j]) < 0)
         {
            ok = false;
            break;
         }
   }
   if (ok)
      ok = drmModeAtomicCommit(drm.fd, request, 0, NULL) == 0;
   if (request)
      drmModeAtomicFree(request);
   if (ok)
      d->visible = fb != 0;
   return ok;
}

static void rgds_dual_hide(struct rgds_dual *d)
{
   if (d->visible)
      rgds_dual_commit(d, 0);
}

static bool rgds_dual_frame(struct rgds_dual *d, const void *frame, unsigned pitch)
{
   struct modeset_buf *page = &d->pages[d->index];
   unsigned y;

   if (!frame)
      return d->visible;
   if (pitch < 256U * 4)
      return false;
   for (y = 0; y < 384; y++)
      memcpy(page->map + y * page->stride,
            (const uint8_t *)frame + y * pitch, 256 * 4);
   if (!rgds_dual_commit(d, page->fb_id))
   {
      RARCH_WARN("[RGDS] DS dual scanout failed: %s\n", strerror(errno));
      rgds_dual_hide(d);
      d->enabled = false;
      return false;
   }
   if (!d->presented)
   {
      RARCH_LOG("[RGDS] DS frame scanout: framebuffer %u, upper rows 0-191 and lower rows 192-383.\n", page->fb_id);
      d->presented = true;
   }
   d->index ^= 1;
   return true;
}

static void rgds_dual_close(struct rgds_dual *d)
{
   rgds_dual_hide(d);
   rgds_dual_free_page(&d->pages[0]);
   rgds_dual_free_page(&d->pages[1]);
}
