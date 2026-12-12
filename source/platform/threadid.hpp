#pragma once

// Capture the application's main thread before worker threads start. On the
// 3DS, libctru already distinguishes the main thread as a null Thread handle.
extern "C" void platformThreadInit();
bool platformIsMainThread();
