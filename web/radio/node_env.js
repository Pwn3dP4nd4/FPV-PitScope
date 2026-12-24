// Las pruebas con Node (CMakeLists.txt): las variables KP_* de la consola, que Emscripten no pasa a getenv()
Module['preRun'] = [].concat(Module['preRun'] || [], () => {
  for (const k in process.env) if (k.startsWith('KP_')) ENV[k] = process.env[k];
});
