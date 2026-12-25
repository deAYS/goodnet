// Internal to wvshim: what extensions.cpp needs from wvshim.cpp, which owns the environment and
// its profile. Every function runs on the thread that made the environment.
#ifndef WVSHIM_ENV_INTERNAL_H
#define WVSHIM_ENV_INTERNAL_H

#include <functional>
#include <memory>

#include "wvshim.h"

struct ICoreWebView2Profile;

// Whether env is the normal environment, the only one whose profile takes extensions.
bool env_takes_extensions(wv_env* env);

// False once env is released; an answer checks it before it runs.
std::shared_ptr<bool> env_alive(wv_env* env);

// Runs fn with the normal profile of env: at once when a view has it, otherwise once the hidden
// view made for it does. fn gets nullptr when there is no profile.
void env_profile(wv_env* env, std::function<void(ICoreWebView2Profile*)> fn);

// Runs fn from the message loop, after the current call returns.
void post_later(std::function<void()> fn);

#endif
