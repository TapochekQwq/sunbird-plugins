(() => {
  // Missing until you press "Allow Native Code"; the plugin then reloads by itself.
  if (!phoenix.native) return;

  phoenix.native.load("__DLL_URL__", "__DLL_SHA256__").catch((error) => {
    const text = String(error);
    // Sunbird is showing its permission dialog for an updated library.
    if (text.includes("hasn't allowed")) return;
    phoenix.log.error(text);
    phoenix.ui?.toast?.("Camera Mirror failed to start: see the console for details");
  });
})();
