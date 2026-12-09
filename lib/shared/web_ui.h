// web_ui.h - shared web UI plumbing
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#ifdef ESP32
  #include <ESPAsyncWebServer.h>
  using WebReq = AsyncWebServerRequest*;
  using WebMethod = WebRequestMethodComposite;
#else
  #include <ESP8266WebServer.h>
  using WebReq = void*;
  using WebMethod = HTTPMethod;
#endif

// Sketch-supplied hooks. All optional.
typedef void (*WebStatusJsonFn)(JsonDocument& doc);     // append fields to /api/status
typedef void (*WebConfigJsonFn)(JsonDocument& doc);     // append fields to /api/config
typedef bool (*WebConsoleHelpFn)(void);                 // print sketch /help lines via consoleLog; return true if handled
typedef void (*WebExtraRoutesFn)(void);                 // register additional routes on `webServer`
typedef void (*WebDeferredFn)(void);                    // run sketch-side deferred work each loop
typedef void (*WebRouteFn)(WebReq req);

void setWebStatusJsonFn(WebStatusJsonFn fn);
void setWebConfigJsonFn(WebConfigJsonFn fn);
void setWebConsoleHelpFn(WebConsoleHelpFn fn);
void setWebExtraRoutesFn(WebExtraRoutesFn fn);
void setWebDeferredFn(WebDeferredFn fn);

void startMainWebUi();
void serviceMainWebUi();
void serviceDeferredWebActions();

// Helpers exposed for sketch endpoints
void webOn(const char* uri, WebMethod method, WebRouteFn fn);
void webSendJsonDoc(WebReq req, JsonDocument& doc, int code = 200);
void webSendOk(WebReq req, const char* msg);
void webSendError(WebReq req, const char* msg, int code = 400);
bool webHasArg(WebReq req, const char* name);
String webArg(WebReq req, const char* name);
