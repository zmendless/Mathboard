// org.freedesktop.portal.Screenshot through GIO, loaded with dlopen: Pardus (X11) never needs it, and every
// Wayland desktop that has the portal has GIO.
#include "portal.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void *GPtr;
typedef struct { unsigned domain; int code; char *message; } GErr;
typedef void (*SignalCb)(GPtr conn, const char *sender, const char *path, const char *iface, const char *signal, GPtr params, void *data);

static struct {
  int tried, ok;
  GPtr conn;
  GPtr (*bus_get_sync)(int type, GPtr cancellable, GErr **err);
  const char *(*unique_name)(GPtr conn);
  unsigned (*subscribe)(GPtr conn, const char *sender, const char *iface, const char *member, const char *path,
                        const char *arg0, int flags, SignalCb cb, void *data, GPtr free_fn);
  void (*unsubscribe)(GPtr conn, unsigned id);
  GPtr (*call_sync)(GPtr conn, const char *dest, const char *path, const char *iface, const char *method, GPtr params,
                    GPtr reply_type, int flags, int timeout, GPtr cancellable, GErr **err);
  GPtr (*parse)(GPtr type, const char *text, const char *limit, const char **endptr, GErr **err);
  void (*get)(GPtr v, const char *format, ...);
  int (*lookup)(GPtr dict, const char *key, const char *format, ...);
  void (*unref)(GPtr v);
  int (*iteration)(GPtr context, int may_block);
  char *(*filename_from_uri)(const char *uri, char **hostname, GErr **err);
  void (*free)(void *p);
  void (*error_free)(GErr *e);
  // the question asked: its signal subscription, and the answer once it comes
  unsigned sub; int asking, answer; char *path;
} G;

static int load(void) {
  if (G.tried) return G.ok;
  G.tried = 1;
  void *h = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
  if (!h) return 0;
#define SYM(field, name) if (!(*(void **)&G.field = dlsym(h, name))) return 0
  SYM(bus_get_sync, "g_bus_get_sync"); SYM(unique_name, "g_dbus_connection_get_unique_name");
  SYM(subscribe, "g_dbus_connection_signal_subscribe"); SYM(unsubscribe, "g_dbus_connection_signal_unsubscribe");
  SYM(call_sync, "g_dbus_connection_call_sync"); SYM(parse, "g_variant_parse"); SYM(get, "g_variant_get");
  SYM(lookup, "g_variant_lookup"); SYM(unref, "g_variant_unref"); SYM(iteration, "g_main_context_iteration");
  SYM(filename_from_uri, "g_filename_from_uri"); SYM(free, "g_free"); SYM(error_free, "g_error_free");
#undef SYM
  GErr *err = NULL;
  G.conn = G.bus_get_sync(2 /* G_BUS_TYPE_SESSION */, NULL, &err);
  if (!G.conn) { if (err) G.error_free(err); return 0; }
  G.ok = 1;
  return 1;
}

// Request::Response (u response, a{sv} results): 0 done (results["uri"]), 1 cancelled, 2 failed.
static void on_response(GPtr conn, const char *sender, const char *path, const char *iface, const char *signal, GPtr params, void *data) {
  (void)conn; (void)sender; (void)path; (void)iface; (void)signal; (void)data;
  if (!G.asking) return;
  unsigned code = 2;
  GPtr results = NULL;
  G.get(params, "(u@a{sv})", &code, &results);
  char *uri = NULL;
  G.answer = code == 1 ? -2 : -1;
  if (code == 0 && results && G.lookup(results, "uri", "s", &uri) && uri) {
    char *file = G.filename_from_uri(uri, NULL, NULL);
    if (file) { G.path = strdup(file); G.free(file); G.answer = G.path ? 1 : -1; }
    G.free(uri);
  }
  if (results) G.unref(results);
  G.asking = 0;
}

void portal_shot_cancel(void) {
  if (G.sub) { G.unsubscribe(G.conn, G.sub); G.sub = 0; }
  G.asking = 0; G.answer = 0;
  free(G.path); G.path = NULL;
}

int portal_shot_start(const char *parent, int interactive) {
  if (!load()) return 0;
  portal_shot_cancel();
  static unsigned count;
  char token[64], path[300], args[400];
  snprintf(token, sizeof token, "mathboard_%d_%u", (int)getpid(), ++count);
  // the answer comes on a path made from our bus name (":1.42" -> "1_42") and the token
  const char *name = G.unique_name(G.conn);
  if (!name || name[0] != ':') return 0;
  int n = snprintf(path, sizeof path, "/org/freedesktop/portal/desktop/request/");
  for (const char *c = name + 1; *c && n < (int)sizeof path - 1; c++) path[n++] = *c == '.' ? '_' : *c;
  path[n] = 0;
  snprintf(path + n, sizeof path - n, "/%s", token);
  // subscribed before asking, so the answer can't come first
  G.sub = G.subscribe(G.conn, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Request", "Response", path, NULL, 0, on_response, NULL, NULL);
  snprintf(args, sizeof args, "('%s', {'handle_token': <'%s'>, 'interactive': <%s>})", parent, token, interactive ? "true" : "false");
  GErr *err = NULL;
  GPtr params = G.parse(NULL, args, NULL, NULL, &err);
  if (!params) { if (err) G.error_free(err); portal_shot_cancel(); return 0; }
  G.asking = 1;
  GPtr reply = G.call_sync(G.conn, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Screenshot",
                           "Screenshot", params, NULL, 0, 5000, NULL, &err); // params is floating: the call takes it
  if (!reply) { if (err) G.error_free(err); portal_shot_cancel(); return 0; }
  G.unref(reply);
  return 1;
}

int portal_shot_poll(char **path) {
  if (!G.ok || !G.sub) return -1;
  while (G.iteration(NULL, 0)) {}
  if (G.asking) return 0;
  int a = G.answer;
  if (a == 1) { *path = G.path; G.path = NULL; }
  portal_shot_cancel();
  return a;
}

// ---- GNOME's screen recording service: one frame, silently ----

#include <time.h>

typedef struct { GPtr memory; int flags; uint8_t *data; size_t size, maxsize; GPtr user_data[4], reserved[4]; } MapInfo;
static struct {
  int tried, ok;
  int (*init_check)(int *argc, char ***argv, GErr **err);
  GPtr (*parse_launch)(const char *desc, GErr **err);
  GPtr (*bin_get_by_name)(GPtr bin, const char *name);
  int (*set_state)(GPtr element, int state);
  void (*emit_by_name)(GPtr instance, const char *signal, ...);
  GPtr (*sample_get_buffer)(GPtr sample);
  GPtr (*sample_get_caps)(GPtr sample);
  GPtr (*caps_get_structure)(GPtr caps, unsigned index);
  int (*structure_get_int)(GPtr st, const char *field, int *v);
  int (*buffer_map)(GPtr buf, MapInfo *info, int flags);
  void (*buffer_unmap)(GPtr buf, MapInfo *info);
  void (*mini_object_unref)(GPtr obj);
  void (*object_unref)(GPtr obj);
} GS;

static int load_gst(void) {
  if (GS.tried) return GS.ok;
  GS.tried = 1;
  void *h = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_LOCAL), *go = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
  if (!h || !go) return 0;
#define SYM(lib, field, name) if (!(*(void **)&GS.field = dlsym(lib, name))) return 0
  SYM(h, init_check, "gst_init_check"); SYM(h, parse_launch, "gst_parse_launch"); SYM(h, bin_get_by_name, "gst_bin_get_by_name");
  SYM(h, set_state, "gst_element_set_state"); SYM(go, emit_by_name, "g_signal_emit_by_name");
  SYM(h, sample_get_buffer, "gst_sample_get_buffer"); SYM(h, sample_get_caps, "gst_sample_get_caps");
  SYM(h, caps_get_structure, "gst_caps_get_structure"); SYM(h, structure_get_int, "gst_structure_get_int");
  SYM(h, buffer_map, "gst_buffer_map"); SYM(h, buffer_unmap, "gst_buffer_unmap");
  SYM(h, mini_object_unref, "gst_mini_object_unref"); SYM(h, object_unref, "gst_object_unref");
#undef SYM
  if (!GS.init_check(NULL, NULL, NULL)) return 0;
  GS.ok = 1;
  return 1;
}

static double mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static unsigned cast_node;
static void on_stream_added(GPtr conn, const char *sender, const char *path, const char *iface, const char *signal, GPtr params, void *data) {
  (void)conn; (void)sender; (void)path; (void)iface; (void)signal; (void)data;
  G.get(params, "(u)", &cast_node);
}

// A D-Bus call to mutter returning an object path ("(o)"), copied into out; 0 if it failed.
static int call_path(const char *dest, const char *obj, const char *iface, const char *method, const char *args, char *out, size_t n) {
  GErr *err = NULL;
  GPtr params = args ? G.parse(NULL, args, NULL, NULL, &err) : NULL;
  if (args && !params) { if (err) G.error_free(err); return 0; }
  GPtr reply = G.call_sync(G.conn, dest, obj, iface, method, params, NULL, 0, 3000, NULL, &err);
  if (!reply) { if (err) G.error_free(err); return 0; }
  if (out) { const char *p = NULL; G.get(reply, "(&o)", &p); snprintf(out, n, "%s", p ? p : ""); }
  G.unref(reply);
  return 1;
}

uint32_t *mutter_shot(int x, int y, int w, int h, int *ow, int *oh) {
  if (!load() || !load_gst()) return NULL;
  const char *SC = "org.gnome.Mutter.ScreenCast";
  char session[256], stream[256], args[200];
  if (!call_path(SC, "/org/gnome/Mutter/ScreenCast", SC, "CreateSession", "(@a{sv} {},)", session, sizeof session)) return NULL;
  uint32_t *px = NULL;
  unsigned sub = 0;
  GPtr pipe = NULL, sink = NULL;
  snprintf(args, sizeof args, "(%d, %d, %d, %d, {'cursor-mode': <uint32 0>})", x, y, w, h); // without the pointer
  if (!call_path(SC, session, "org.gnome.Mutter.ScreenCast.Session", "RecordArea", args, stream, sizeof stream)) goto done;
  cast_node = 0;
  sub = G.subscribe(G.conn, SC, "org.gnome.Mutter.ScreenCast.Stream", "PipeWireStreamAdded", stream, NULL, 0, on_stream_added, NULL, NULL);
  if (!call_path(SC, session, "org.gnome.Mutter.ScreenCast.Session", "Start", NULL, NULL, 0)) goto done;
  for (double t0 = mono_ms(); !cast_node && mono_ms() - t0 < 2000;) {
    if (!G.iteration(NULL, 0)) { struct timespec ts = { 0, 2000000 }; nanosleep(&ts, NULL); }
  }
  if (!cast_node) goto done;
  char desc[300];
  snprintf(desc, sizeof desc, "pipewiresrc path=%u always-copy=true ! videoconvert ! video/x-raw,format=BGRx ! appsink name=s max-buffers=1 drop=true sync=false", cast_node);
  pipe = GS.parse_launch(desc, NULL);
  if (!pipe) goto done;
  sink = GS.bin_get_by_name(pipe, "s");
  if (!sink) goto done;
  GS.set_state(pipe, 4 /* PLAYING */);
  GPtr sample = NULL;
  GS.emit_by_name(sink, "try-pull-sample", (uint64_t)2000000000, &sample); // the first frame, within 2 s
  if (!sample) goto done;
  int fw = 0, fh = 0;
  GPtr caps = GS.sample_get_caps(sample), buf = GS.sample_get_buffer(sample);
  GPtr st = caps ? GS.caps_get_structure(caps, 0) : NULL;
  MapInfo mi;
  memset(&mi, 0, sizeof mi);
  if (st && buf && GS.structure_get_int(st, "width", &fw) && GS.structure_get_int(st, "height", &fh) && fw > 0 && fh > 0 &&
      GS.buffer_map(buf, &mi, 1 /* READ */)) {
    size_t stride = mi.size / (size_t)fh;
    if (stride >= (size_t)fw * 4 && (px = malloc((size_t)fw * fh * 4))) {
      for (int r = 0; r < fh; r++) {
        const uint32_t *src = (const uint32_t *)(mi.data + stride * r);
        for (int c = 0; c < fw; c++) px[(size_t)r * fw + c] = 0xff000000u | src[c]; // BGRx: 0x..RRGGBB
      }
      *ow = fw; *oh = fh;
    }
    GS.buffer_unmap(buf, &mi);
  }
  GS.mini_object_unref(sample);
done:
  if (pipe) { GS.set_state(pipe, 1 /* NULL */); if (sink) GS.object_unref(sink); GS.object_unref(pipe); }
  if (sub) G.unsubscribe(G.conn, sub);
  call_path(SC, session, "org.gnome.Mutter.ScreenCast.Session", "Stop", NULL, NULL, 0);
  return px;
}
