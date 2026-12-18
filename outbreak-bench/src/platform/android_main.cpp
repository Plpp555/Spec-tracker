// Outbreak Bench - Android entry point: NativeActivity + android_native_app_glue.
// The Java side (MainActivity) only makes the window immersive and shows error dialogs; everything else runs in native code.
#include <android/input.h>
#include <android/keycodes.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <memory>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/cli.h"

namespace {

struct Host {
  android_app* state = nullptr;
  JNIEnv* env = nullptr;
  std::unique_ptr<ob::App> app;
  ob::AppOptions options;
  bool optionsReady = false;
  bool windowReady = false;
  bool backConsumed = false;
  bool failed = false;
};

// JNI wants modified UTF-8: four byte sequences (characters outside the basic plane) are dropped.
std::string jniSafe(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = (unsigned char)s[i];
    size_t n = c >= 0xf0 ? 4 : (c >= 0xe0 ? 3 : (c >= 0xc0 ? 2 : 1));
    if (i + n > s.size()) break;
    if (n < 4) out.append(s, i, n);
    i += n;
  }
  return out;
}

bool clearJavaException(JNIEnv* env) {
  if (env->ExceptionCheck()) {
    env->ExceptionClear();
    return true;
  }
  return false;
}

std::string launchArguments(Host& h) {
  JNIEnv* env = h.env;
  jobject act = h.state->activity->clazz;
  jclass cls = env->GetObjectClass(act);
  jmethodID mid = env->GetMethodID(cls, "getLaunchArguments", "()Ljava/lang/String;");
  std::string out;
  if (mid && !clearJavaException(env)) {
    jstring js = (jstring)env->CallObjectMethod(act, mid);
    if (!clearJavaException(env) && js) {
      const char* c = env->GetStringUTFChars(js, nullptr);
      if (c) {
        out = c;
        env->ReleaseStringUTFChars(js, c);
      }
      env->DeleteLocalRef(js);
    }
  }
  clearJavaException(env);
  env->DeleteLocalRef(cls);
  return out;
}

void showFatal(Host& h, const std::string& text) {
  __android_log_print(ANDROID_LOG_ERROR, "OutbreakBench", "%s", text.c_str());
  JNIEnv* env = h.env;
  jobject act = h.state->activity->clazz;
  jclass cls = env->GetObjectClass(act);
  jmethodID mid = env->GetMethodID(cls, "showFatalError", "(Ljava/lang/String;)V");
  if (mid && !clearJavaException(env)) {
    jstring js = env->NewStringUTF(jniSafe(text).c_str());
    env->CallVoidMethod(act, mid, js);
    clearJavaException(env);
    if (js) env->DeleteLocalRef(js);
  } else {
    clearJavaException(env);
    ANativeActivity_finish(h.state->activity);
  }
  env->DeleteLocalRef(cls);
}

// "Share" button of the result screen: Android's share sheet
void shareText(Host& h, const std::string& text) {
  JNIEnv* env = h.env;
  jobject act = h.state->activity->clazz;
  jclass cls = env->GetObjectClass(act);
  jmethodID mid = env->GetMethodID(cls, "shareText", "(Ljava/lang/String;)V");
  if (mid && !clearJavaException(env)) {
    jstring js = env->NewStringUTF(jniSafe(text).c_str());
    env->CallVoidMethod(act, mid, js);
    clearJavaException(env);
    if (js) env->DeleteLocalRef(js);
  }
  clearJavaException(env);
  env->DeleteLocalRef(cls);
}

bool prepareOptions(Host& h) {
  if (h.optionsReady) return true;
  ob::AppOptions opt;
  const std::string line = launchArguments(h);
  std::string msg;
  if (!line.empty() && !ob::parseCommandLine(ob::splitArguments(line), &opt, &msg)) {
    showFatal(h, msg);
    return false;
  }
  if (opt.dataDir.empty()) {
    const ANativeActivity* act = h.state->activity;
    opt.dataDir = act->externalDataPath ? act->externalDataPath : (act->internalDataPath ? act->internalDataPath : "/data/local/tmp");
  }
  opt.headless = false;
  h.options = opt;
  h.optionsReady = true;
  return true;
}

void resizeFromWindow(Host& h) {
  ANativeWindow* w = h.state->window;
  if (!w || !h.app) return;
  const int pw = ANativeWindow_getWidth(w), ph = ANativeWindow_getHeight(w);
  if (pw > 0 && ph > 0) h.app->resize((ob::u32)pw, (ob::u32)ph);
}

void onCmd(android_app* a, int32_t cmd) {
  Host& h = *(Host*)a->userData;
  switch (cmd) {
    case APP_CMD_INIT_WINDOW: {
      if (!a->window || h.failed) break;
      if (!h.app) {
        if (!prepareOptions(h)) {
          h.failed = true;
          break;
        }
        std::unique_ptr<ob::App> app(new ob::App());
        std::string err;
        if (!app->init(h.options, &err)) {
          h.failed = true;
          showFatal(h, "Outbreak Bench を開始できません。\n\n" + err +
                           "\n\nこの端末は Vulkan 1.0 に対応していないか、グラフィックスドライバに問題がある可能性があります。");
          break;
        }
        app->setTouchMode(true);
        app->setExportHandler([&h](const std::string& text) { shareText(h, text); }, "共有");
        h.app = std::move(app);
      }
      ob::NativeWindow nw;
      nw.handle0 = a->window;
      const int pw = ANativeWindow_getWidth(a->window), ph = ANativeWindow_getHeight(a->window);
      h.app->setWindow(nw, (ob::u32)(pw > 0 ? pw : 1), (ob::u32)(ph > 0 ? ph : 1));
      h.windowReady = true;
      break;
    }
    case APP_CMD_TERM_WINDOW:
      h.windowReady = false;
      if (h.app) h.app->clearWindow();
      break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONTENT_RECT_CHANGED:
    case APP_CMD_CONFIG_CHANGED: resizeFromWindow(h); break;
    default: break;
  }
}

bool mapKey(int32_t code, ob::Key* out) {
  switch (code) {
    case AKEYCODE_DPAD_UP: *out = ob::Key::Up; return true;
    case AKEYCODE_DPAD_DOWN: *out = ob::Key::Down; return true;
    case AKEYCODE_DPAD_LEFT: *out = ob::Key::Left; return true;
    case AKEYCODE_DPAD_RIGHT: *out = ob::Key::Right; return true;
    case AKEYCODE_DPAD_CENTER:
    case AKEYCODE_ENTER:
    case AKEYCODE_NUMPAD_ENTER:
    case AKEYCODE_BUTTON_A: *out = ob::Key::Enter; return true;
    case AKEYCODE_SPACE: *out = ob::Key::Space; return true;
    case AKEYCODE_ESCAPE:
    case AKEYCODE_BUTTON_B: *out = ob::Key::Escape; return true;
    case AKEYCODE_TAB: *out = ob::Key::Tab; return true;
    default: return false;
  }
}

int32_t onInput(android_app* a, AInputEvent* e) {
  Host& h = *(Host*)a->userData;
  if (!h.app) return 0;
  const int32_t type = AInputEvent_getType(e);
  if (type == AINPUT_EVENT_TYPE_MOTION) {
    const int32_t action = AMotionEvent_getAction(e) & AMOTION_EVENT_ACTION_MASK;
    // the user interface is operated with a single pointer (first finger or mouse)
    const float x = AMotionEvent_getX(e, 0), y = AMotionEvent_getY(e, 0);
    switch (action) {
      case AMOTION_EVENT_ACTION_DOWN: h.app->pointer(0, ob::PointerPhase::Down, x, y); break;
      case AMOTION_EVENT_ACTION_UP: h.app->pointer(0, ob::PointerPhase::Up, x, y); break;
      case AMOTION_EVENT_ACTION_CANCEL: h.app->pointer(0, ob::PointerPhase::Cancel, x, y); break;
      case AMOTION_EVENT_ACTION_MOVE:
      case AMOTION_EVENT_ACTION_HOVER_MOVE: h.app->pointer(0, ob::PointerPhase::Move, x, y); break;
      default: break;
    }
    return 1;
  }
  if (type == AINPUT_EVENT_TYPE_KEY) {
    const int32_t code = AKeyEvent_getKeyCode(e), act = AKeyEvent_getAction(e);
    if (code == AKEYCODE_BACK) {
      if (act == AKEY_EVENT_ACTION_DOWN) {
        if (AKeyEvent_getRepeatCount(e) == 0) h.backConsumed = h.app->back();
        return h.backConsumed ? 1 : 0;
      }
      const bool consumed = h.backConsumed;
      h.backConsumed = false;
      return consumed ? 1 : 0;
    }
    ob::Key k;
    if (mapKey(code, &k)) {
      if (act == AKEY_EVENT_ACTION_DOWN) {
        const bool arrow = (k == ob::Key::Left || k == ob::Key::Right || k == ob::Key::Up || k == ob::Key::Down);
        if (arrow || AKeyEvent_getRepeatCount(e) == 0) h.app->key(k);
      }
      return 1;
    }
  }
  return 0;
}

}  // namespace

void android_main(android_app* state) {
  Host host;
  host.state = state;
  state->userData = &host;
  state->onAppCmd = onCmd;
  state->onInputEvent = onInput;
  state->activity->vm->AttachCurrentThread(&host.env, nullptr);

  bool quitting = false;
  while (!state->destroyRequested) {
    // block while there is nothing to draw; poll while a window exists
    for (;;) {
      const bool active = host.app && host.windowReady && !quitting;
      int events = 0;
      android_poll_source* source = nullptr;
      const int ident = ALooper_pollOnce(active ? 0 : -1, nullptr, &events, (void**)&source);
      if (ident < 0) break;
      if (source) source->process(state, source);
      if (state->destroyRequested) break;
    }
    if (state->destroyRequested) break;
    if (host.app && host.windowReady && !quitting) {
      if (!host.app->frame()) {  // the app wants to quit (menu: back, an automatic run has finished) or has failed
        quitting = true;
        host.windowReady = false;
        if (host.app->needsExternalMessage()) {
          showFatal(host, "Outbreak Bench を続行できません。\n\n" + host.app->fatalMessage());  // closes the app when dismissed
        } else {
          ANativeActivity_finish(state->activity);
        }
      }
    }
  }

  if (host.app) {
    host.app->clearWindow();
    host.app->shutdown();
    host.app.reset();
  }
  state->activity->vm->DetachCurrentThread();
}
