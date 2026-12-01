"use strict";
/*
 * KeyFob Desktop — minimal Electron wrapper around the WebHID manager app.
 *
 * Loads ../webapp/index.html and grants the 'hid' permission so the same
 * WebHID code path works outside a browser. No nodeIntegration: the renderer
 * stays a plain web page, identical to the browser version.
 */
const { app, BrowserWindow, session, dialog } = require("electron");
const path = require("node:path");

/* KeyFob's compiled-in USB identity (usb_descriptors.c / CMakeLists.txt). */
const KF_VID = 0x1234;
const KF_PID = 0x4001;

const isKeyFob = (device) =>
  device.vendorId === KF_VID && device.productId === KF_PID;

function createWindow() {
  const win = new BrowserWindow({
    width: 1080,
    height: 760,
    minWidth: 860,
    minHeight: 560,
    title: "KeyFob Manager",
    backgroundColor: "#10151d",
    webPreferences: {
      preload: path.join(__dirname, "preload.js"),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
    },
  });
  win.setMenuBarVisibility(false);
  // Dev run (`npm start`): load ../webapp directly. Packaged app: load the
  // copy electron-builder places in resources (see extraResources).
  const webappDir = app.isPackaged
    ? path.join(process.resourcesPath, "webapp")
    : path.join(__dirname, "..", "webapp");
  win.loadFile(path.join(webappDir, "index.html"));
}

app.whenReady().then(() => {
  // Grant HID permission requests (device chooser) and existing-device access.
  session.defaultSession.setPermissionRequestHandler((_wc, permission, cb) => {
    cb(permission === "hid");
  });
  session.defaultSession.setPermissionCheckHandler((_wc, permission) => permission === "hid");

  // Auto-grant the KeyFob device so navigator.hid.getDevices() finds it
  // without any chooser (Electron has no built-in HID picker UI).
  session.defaultSession.setDevicePermissionHandler((details) =>
    details.deviceType === "hid" && isKeyFob(details.device));

  // requestDevice() fallback: auto-select KeyFob, otherwise offer a simple list.
  session.defaultSession.on("select-hid-device", async (event, details, callback) => {
    event.preventDefault();
    const kf = details.deviceList.find(isKeyFob);
    if (kf) { callback(kf); return; }
    if (!details.deviceList.length) { callback(); return; }
    const buttons = details.deviceList.map(d => d.productName || "HID device");
    buttons.push("Cancel");
    const { response } = await dialog.showMessageBox({
      type: "question",
      title: "Select device",
      message: "Choose a device to connect to",
      buttons,
      cancelId: buttons.length - 1,
    });
    callback(response < details.deviceList.length ? details.deviceList[response] : undefined);
  });

  createWindow();
  app.on("activate", () => {
    if (BrowserWindow.getAllWindows().length === 0) createWindow();
  });
});

app.on("window-all-closed", () => {
  if (process.platform !== "darwin") app.quit();
});
