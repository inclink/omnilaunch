#pragma once
#include <memory>
#include <string>
namespace switchu::video { struct VideoPlayer { static inline nxui::Texture frame; static inline int alive = 0; double at = 0, len = 20; bool paused = false; int opening = 6; VideoPlayer() { ++alive; } ~VideoPlayer() { --alive; }
    bool open(const std::string& p, bool, bool) { return p != "bad"; } bool isPaused() const { return paused; } void setPaused(bool p) { paused = p; } bool hasEnded() const { return at >= len; } void seek(double t) { at = t < 0 ? 0 : t > len ? len : t; }
    double position() const { return at; } double duration() const { return opening > 0 ? 0 : len; } void mixAudio(short*, int, float) {} const nxui::Texture* texture() const { return opening > 0 ? nullptr : &frame; } void tick(float dt) { if (opening > 0) --opening; else if (!paused) at += dt; } }; }
