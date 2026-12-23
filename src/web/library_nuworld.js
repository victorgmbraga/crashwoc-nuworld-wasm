// The page's side of src/web/web.c. Module.nuworld is web/app.js's: { files, onprogress, onstate, printed }.
addToLibrary({
  $nwPage: () => Module['nuworld'] || {},

  nw_js_file__proxy: 'sync',
  nw_js_file__deps: ['$nwPage', '$UTF8ToString'],
  nw_js_file: (name) => {
    const wanted = UTF8ToString(name).toLowerCase();
    return (nwPage()['files'] || []).findIndex((file) => file.name.toLowerCase() === wanted);
  },

  nw_js_file_size__proxy: 'sync',
  nw_js_file_size__deps: ['$nwPage'],
  nw_js_file_size: (file) => nwPage()['files'][file].size,

  // Only the part asked for enters memory. Not an async function: the calling thread's half would return a promise too.
  nw_js_file_read__proxy: 'sync',
  nw_js_file_read__async: true,
  nw_js_file_read__deps: ['$nwPage'],
  nw_js_file_read: (file, offset, dst, size) =>
    nwPage()['files'][file].slice(offset, offset + size).arrayBuffer().then((part) => {
      HEAPU8.set(new Uint8Array(part), dst);
      return part.byteLength;
    }, (e) => {
      err(`file read: ${e}`);
      nwPage()['onstate']?.('unreadable', 1);
      return -1;
    }),

  // On the thread that ends. What it printed goes to the page as messages, which the call of nw_js_exit may overtake: this
  // one is the last of them, and the page's "printed" waits for it.
  nw_js_last_line: () => {
    if (ENVIRONMENT_IS_PTHREAD) {
      Module['printErr']?.('\x04');
    }
  },

  // While the page's half counts as alive, onExit is not called; while it does not, the caller goes on to the C runtime's
  // cleanup, which waits for the threads that ended here.
  nw_js_exit__proxy: 'async',
  nw_js_exit__deps: ['$nwPage', 'proc_exit', '$keepRuntimeAlive', '$runtimeKeepalivePop', '$runtimeKeepalivePush'],
  nw_js_exit: (code) => {
    const exit = () => {
      while (keepRuntimeAlive()) {
        runtimeKeepalivePop();
      }
      try {
        _proc_exit(code);
      } catch (e) {
        if (!(e instanceof ExitStatus)) {
          throw e;
        }
      } finally {
        runtimeKeepalivePush();
      }
    };
    const printed = nwPage()['printed'];
    printed ? printed.then(exit) : exit();
  },

  nw_js_progress__proxy: 'sync',
  nw_js_progress__deps: ['$nwPage'],
  nw_js_progress: (done, total) => (nwPage()['onprogress']?.(done, total) === false ? 0 : 1),

  // On the thread that draws. A context the page does not ask back for never returns.
  nw_js_keep_context__deps: ['$GL'],
  nw_js_keep_context: () => GLctx.canvas.addEventListener('webglcontextlost', (event) => event.preventDefault()),

  nw_js_context_back__deps: ['$GL'],
  nw_js_context_back: () => {
    GL.currentContext.initExtensionsDone = false;
    GL.initExtensions(GL.currentContext);
  },

  nw_js_state__proxy: 'async',
  nw_js_state__deps: ['$nwPage', '$UTF8ToString'],
  nw_js_state: (state, value) => nwPage()['onstate']?.(UTF8ToString(state), value),
});
