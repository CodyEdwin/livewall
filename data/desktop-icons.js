// LiveWall desktop icon layer. Injected as a UserScript into every desktop
// wallpaper document; rendered above the wallpaper and driven by the engine
// through window.__livewallDesktopIconsSet(enabled, payloadJson).
(function () {
  'use strict';
  if (window.__livewallDesktopIconsInstalled) return;
  window.__livewallDesktopIconsInstalled = true;

  var state = {
    enabled: false,
    dir: '',
    inset: { top: 0, left: 0, right: 0, bottom: 0 },
    items: [],
    selectedId: null,
    selectedKey: null,
    menuOpen: false,
    menuTargetKey: null,
    root: null,
    grid: null,
    menu: null,
    pending: null
  };

  var CSS = [
    '#lw-desktop-icons{position:fixed !important;left:0 !important;top:0 !important;right:0 !important;bottom:0 !important;width:100vw !important;height:100vh !important;margin:0 !important;padding:0 !important;z-index:2147483000 !important;pointer-events:none !important;font-family:"Cantarell","Noto Sans","DejaVu Sans",Arial,sans-serif !important;font-size:12px !important;line-height:1.2 !important;color:#fff !important;text-align:left !important;user-select:none !important;-webkit-user-select:none !important;overflow:hidden !important;box-sizing:border-box !important;background:transparent !important;transform:none !important;}',
    '#lw-desktop-icons *{box-sizing:border-box !important;}',
    '#lw-desktop-icons .lw-di-grid{position:absolute !important;left:0 !important;top:0 !important;right:0 !important;bottom:0 !important;width:100% !important;height:100% !important;margin:0 !important;padding:14px !important;display:grid !important;grid-auto-flow:column !important;grid-template-rows:repeat(auto-fill, 96px) !important;grid-auto-columns:96px !important;gap:6px 10px !important;align-content:start !important;justify-content:start !important;pointer-events:none !important;background:transparent !important;}',
    '#lw-desktop-icons .lw-di-item{width:96px !important;height:96px !important;margin:0 !important;padding:4px 2px !important;display:flex !important;flex-direction:column !important;align-items:center !important;justify-content:flex-start !important;pointer-events:auto !important;cursor:default !important;border-radius:7px !important;border:1px solid transparent !important;background:rgba(0,0,0,0.001) !important;overflow:hidden !important;position:relative !important;float:none !important;text-align:center !important;}',
    '#lw-desktop-icons .lw-di-item:hover{background:rgba(255,255,255,0.16) !important;border-color:rgba(255,255,255,0.18) !important;}',
    '#lw-desktop-icons .lw-di-item.lw-di-selected{background:rgba(62,132,255,0.42) !important;border-color:rgba(170,205,255,0.85) !important;}',
    '#lw-desktop-icons .lw-di-icon{width:58px !important;height:58px !important;margin:0 auto 2px auto !important;display:flex !important;align-items:center !important;justify-content:center !important;flex:0 0 58px !important;position:relative !important;}',
    '#lw-desktop-icons .lw-di-img{width:56px !important;height:56px !important;max-width:56px !important;max-height:56px !important;object-fit:contain !important;display:block !important;margin:0 !important;padding:0 !important;border:0 !important;background:transparent !important;filter:drop-shadow(0 2px 3px rgba(0,0,0,0.55)) !important;}',
    '#lw-desktop-icons .lw-di-fallback::after{content:attr(data-glyph);display:flex;width:52px;height:52px;align-items:center;justify-content:center;font-size:22px;font-weight:700;color:#fff;background:rgba(40,60,100,0.85);border:1px solid rgba(255,255,255,0.3);border-radius:8px;}',
    '#lw-desktop-icons .lw-di-label{width:90px !important;max-width:90px !important;margin:0 !important;padding:0 2px !important;font-family:inherit !important;font-size:12px !important;font-weight:500 !important;line-height:15px !important;max-height:30px !important;overflow:hidden !important;display:-webkit-box !important;-webkit-line-clamp:2 !important;-webkit-box-orient:vertical !important;text-overflow:ellipsis !important;word-break:break-word !important;text-align:center !important;color:#fff !important;text-shadow:0 1px 3px rgba(0,0,0,0.95),0 0 2px rgba(0,0,0,0.95) !important;background:transparent !important;white-space:normal !important;}',
    '#lw-desktop-icons .lw-di-menu{position:absolute !important;display:none;min-width:196px !important;max-width:260px !important;margin:0 !important;padding:6px !important;background:rgba(22,24,32,0.97) !important;border:1px solid rgba(255,255,255,0.18) !important;border-radius:8px !important;box-shadow:0 10px 30px rgba(0,0,0,0.6) !important;pointer-events:auto !important;z-index:2147483100 !important;font-family:inherit !important;color:#f0f3f8 !important;text-align:left !important;}',
    '#lw-desktop-icons .lw-di-menu-item{display:flex !important;align-items:center !important;justify-content:space-between !important;width:100% !important;margin:0 !important;padding:7px 10px !important;background:transparent !important;border:0 !important;border-radius:5px !important;color:#f0f3f8 !important;font-family:inherit !important;font-size:13px !important;font-weight:400 !important;line-height:18px !important;text-align:left !important;cursor:default !important;box-shadow:none !important;text-transform:none !important;letter-spacing:normal !important;}',
    '#lw-desktop-icons .lw-di-menu-item:hover{background:rgba(76,138,255,0.42) !important;}',
    '#lw-desktop-icons .lw-di-menu-item:disabled{opacity:0.45 !important;}',
    '#lw-desktop-icons .lw-di-menu-accel{font-size:11px !important;opacity:0.65 !important;margin-left:18px !important;color:#cfd6e4 !important;}',
    '#lw-desktop-icons .lw-di-menu-sep{height:1px !important;margin:5px 4px !important;background:rgba(255,255,255,0.13) !important;}'
  ].join('\n');

  function post(action, id) {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.livewallDesktop) {
        window.webkit.messageHandlers.livewallDesktop.postMessage(JSON.stringify({ action: action, id: id || 0 }));
      }
    } catch (e) {}
  }

  function itemById(id) {
    for (var i = 0; i < state.items.length; i++) {
      if (state.items[i].id === id) return state.items[i];
    }
    return null;
  }

  function keyFor(item) {
    if (!item) return null;
    if (item.special) return 'special:' + item.special;
    return 'path:' + (item.path || item.name);
  }

  function itemByKey(key) {
    if (!key) return null;
    for (var i = 0; i < state.items.length; i++) {
      if (keyFor(state.items[i]) === key) return state.items[i];
    }
    return null;
  }

  function glyphFor(item) {
    if (item.special === 'home') return 'H';
    if (item.special === 'trash') return 'T';
    if (item.kind === 'folder') return 'F';
    if (item.kind === 'app') return 'A';
    return 'D';
  }

  function injectStyle() {
    if (document.getElementById('lw-desktop-icons-style')) return;
    var style = document.createElement('style');
    style.id = 'lw-desktop-icons-style';
    style.textContent = CSS;
    (document.head || document.documentElement).appendChild(style);
  }

  function hideMenu() {
    state.menuOpen = false;
    state.menuTargetKey = null;
    if (state.menu) state.menu.style.display = 'none';
  }

  function updateSelection() {
    if (!state.grid) return;
    var children = state.grid.children;
    for (var i = 0; i < children.length; i++) {
      var el = children[i];
      var id = parseInt(el.getAttribute('data-lw-id'), 10);
      if (id === state.selectedId) el.classList.add('lw-di-selected');
      else el.classList.remove('lw-di-selected');
    }
  }

  function selectItem(id) {
    state.selectedId = id;
    var item = itemById(id);
    state.selectedKey = item ? keyFor(item) : null;
    updateSelection();
  }

  function clearSelection() {
    state.selectedId = null;
    state.selectedKey = null;
    updateSelection();
  }

  function render() {
    if (!ensureRoot()) return;
    var root = state.root;
    if (!state.enabled) {
      root.style.display = 'none';
      state.grid.innerHTML = '';
      hideMenu();
      return;
    }
    root.style.display = 'block';
    var grid = state.grid;
    // Keep icons clear of XFCE panels/docks reported through the EWMH work area.
    var ins = state.inset || {};
    var base = 14;
    var padTop = base + Math.max(0, Number(ins.top) || 0);
    var padRight = base + Math.max(0, Number(ins.right) || 0);
    var padBottom = base + Math.max(0, Number(ins.bottom) || 0);
    var padLeft = base + Math.max(0, Number(ins.left) || 0);
    grid.style.setProperty('padding', padTop + 'px ' + padRight + 'px ' + padBottom + 'px ' + padLeft + 'px', 'important');
    grid.innerHTML = '';
    for (var i = 0; i < state.items.length; i++) {
      let item = state.items[i];
      var el = document.createElement('div');
      el.className = 'lw-di-item' + (item.kind === 'special' ? ' lw-di-special' : '');
      el.setAttribute('data-lw-id', String(item.id));
      el.setAttribute('data-lw-kind', item.kind || 'file');
      el.setAttribute('data-lw-name', item.name || '');
      if (item.special) el.setAttribute('data-lw-special', item.special);
      el.title = item.name || '';
      var frame = document.createElement('div');
      frame.className = 'lw-di-icon';
      var img = document.createElement('img');
      img.className = 'lw-di-img';
      img.alt = '';
      img.draggable = false;
      if (item.icon_uri) {
        img.src = item.icon_uri;
      } else {
        img.style.display = 'none';
        frame.classList.add('lw-di-fallback');
        frame.setAttribute('data-glyph', glyphFor(item));
      }
      img.addEventListener('error', function () {
        this.style.display = 'none';
        var f = this.parentNode;
        if (f) {
          f.classList.add('lw-di-fallback');
          f.setAttribute('data-glyph', glyphFor(item));
        }
      });
      frame.appendChild(img);
      var label = document.createElement('div');
      label.className = 'lw-di-label';
      label.textContent = item.name || '';
      el.appendChild(frame);
      el.appendChild(label);
      grid.appendChild(el);
    }
    // Restore the selection by identity when the payload is refreshed.
    state.selectedId = null;
    if (state.selectedKey) {
      for (var j = 0; j < state.items.length; j++) {
        if (keyFor(state.items[j]) === state.selectedKey) {
          state.selectedId = state.items[j].id;
          break;
        }
      }
      if (state.selectedId === null) state.selectedKey = null;
    }
    updateSelection();
  }

  function addMenuItem(label, action, accel) {
    var btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'lw-di-menu-item';
    var span = document.createElement('span');
    span.textContent = label;
    btn.appendChild(span);
    if (accel) {
      var a = document.createElement('span');
      a.className = 'lw-di-menu-accel';
      a.textContent = accel;
      btn.appendChild(a);
    }
    btn.addEventListener('click', function (ev) {
      ev.preventDefault();
      ev.stopPropagation();
      var id = 0;
      if (action === 'open' || action === 'rename' || action === 'trash') {
        var current = itemByKey(state.menuTargetKey);
        if (!current) {
          hideMenu();
          return;
        }
        id = current.id;
      }
      hideMenu();
      post(action, id);
    });
    state.menu.appendChild(btn);
  }

  function addSeparator() {
    var sep = document.createElement('div');
    sep.className = 'lw-di-menu-sep';
    state.menu.appendChild(sep);
  }

  function showMenu(x, y, item) {
    if (!ensureRoot()) return;
    hideMenu();
    var menu = state.menu;
    menu.innerHTML = '';
    state.menuTargetKey = item ? keyFor(item) : '';
    if (item) {
      addMenuItem('Open', 'open', null);
      if (item.kind !== 'special') {
        addMenuItem('Rename', 'rename', 'F2');
        addMenuItem('Move to Trash', 'trash', 'Del');
      }
      addSeparator();
    }
    addMenuItem('New Folder', 'new_folder', null);
    addMenuItem('Refresh', 'refresh', null);
    menu.style.display = 'block';
    menu.style.left = '0px';
    menu.style.top = '0px';
    var rect = menu.getBoundingClientRect();
    var vw = window.innerWidth || document.documentElement.clientWidth || 1280;
    var vh = window.innerHeight || document.documentElement.clientHeight || 720;
    var mx = Math.max(2, Math.min(x, vw - rect.width - 4));
    var my = Math.max(2, Math.min(y, vh - rect.height - 4));
    menu.style.left = Math.round(mx) + 'px';
    menu.style.top = Math.round(my) + 'px';
    state.menuOpen = true;
  }

  function ensureRoot() {
    if (state.root && state.root.parentNode) return true;
    if (!document.body) return false;
    injectStyle();
    var root = document.createElement('div');
    root.id = 'lw-desktop-icons';
    root.style.display = 'none';
    var grid = document.createElement('div');
    grid.className = 'lw-di-grid';
    root.appendChild(grid);
    var menu = document.createElement('div');
    menu.className = 'lw-di-menu';
    menu.style.display = 'none';
    root.appendChild(menu);
    document.body.appendChild(root);
    state.root = root;
    state.grid = grid;
    state.menu = menu;

    function itemElement(target) {
      if (!target || !target.closest) return null;
      return target.closest('.lw-di-item');
    }

    grid.addEventListener('click', function (e) {
      e.stopPropagation();
      var el = itemElement(e.target);
      if (!el) return;
      e.preventDefault();
      hideMenu();
      selectItem(parseInt(el.getAttribute('data-lw-id'), 10));
    });
    grid.addEventListener('dblclick', function (e) {
      e.stopPropagation();
      var el = itemElement(e.target);
      if (!el) return;
      e.preventDefault();
      hideMenu();
      var id = parseInt(el.getAttribute('data-lw-id'), 10);
      selectItem(id);
      post('open', id);
    });
    grid.addEventListener('contextmenu', function (e) {
      e.preventDefault();
      e.stopPropagation();
      var el = itemElement(e.target);
      if (!el) return;
      hideMenu();
      var id = parseInt(el.getAttribute('data-lw-id'), 10);
      selectItem(id);
      var item = itemById(id);
      showMenu(e.clientX, e.clientY, item);
    });
    // Keep icon gestures away from wallpaper mouse handlers.
    ['mousedown', 'mouseup', 'mousemove'].forEach(function (name) {
      grid.addEventListener(name, function (e) {
        if (itemElement(e.target)) e.stopPropagation();
      });
    });
    ['mousedown', 'mouseup', 'click', 'dblclick', 'contextmenu'].forEach(function (name) {
      menu.addEventListener(name, function (e) { e.stopPropagation(); });
    });

    document.addEventListener('contextmenu', function (e) {
      if (!state.enabled) return;
      if (state.root && state.root.contains(e.target)) return;
      e.preventDefault();
      e.stopPropagation();
      hideMenu();
      showMenu(e.clientX, e.clientY, null);
    }, false);

    document.addEventListener('mousedown', function (e) {
      if (!state.enabled) return;
      if (state.root && state.root.contains(e.target)) return;
      hideMenu();
      if (state.selectedId !== null) clearSelection();
    }, true);

    document.addEventListener('keydown', function (e) {
      if (!state.enabled) return;
      var t = e.target;
      if (t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable)) return;
      if (e.key === 'Escape') {
        if (state.menuOpen) {
          hideMenu();
          e.preventDefault();
          e.stopPropagation();
        } else if (state.selectedId !== null) {
          clearSelection();
          e.preventDefault();
          e.stopPropagation();
        }
        return;
      }
      if (e.key === 'F2') {
        var it = itemById(state.selectedId);
        if (it && it.kind !== 'special') {
          e.preventDefault();
          e.stopPropagation();
          hideMenu();
          post('rename', it.id);
        }
        return;
      }
      if (e.key === 'Delete') {
        var it2 = itemById(state.selectedId);
        if (it2 && it2.kind !== 'special') {
          e.preventDefault();
          e.stopPropagation();
          hideMenu();
          post('trash', it2.id);
        }
        return;
      }
      if (e.key === 'Enter') {
        var it3 = itemById(state.selectedId);
        if (it3 && !state.menuOpen) {
          e.preventDefault();
          e.stopPropagation();
          hideMenu();
          post('open', it3.id);
        }
      }
    }, false);
    return true;
  }

  window.__livewallDesktopIconsSet = function (enabled, payload) {
    if (!ensureRoot()) {
      state.pending = [enabled, payload];
      return;
    }
    if (!enabled) {
      state.enabled = false;
      state.dir = '';
      state.inset = { top: 0, left: 0, right: 0, bottom: 0 };
      state.items = [];
      state.selectedId = null;
      state.selectedKey = null;
      hideMenu();
      render();
      return;
    }
    var data = payload;
    if (typeof data === 'string') {
      try { data = JSON.parse(data); } catch (e) { data = null; }
    }
    state.enabled = true;
    state.dir = (data && data.dir) || '';
    var di = (data && data.inset) || {};
    state.inset = {
      top: Math.max(0, Number(di.top) || 0), left: Math.max(0, Number(di.left) || 0),
      right: Math.max(0, Number(di.right) || 0), bottom: Math.max(0, Number(di.bottom) || 0)
    };
    state.items = (data && Array.isArray(data.items)) ? data.items : [];
    // Keep selection across automatic directory refreshes by path.
    state.selectedId = null;
    if (state.selectedKey) {
      var found = false;
      for (var i = 0; i < state.items.length; i++) {
        if (keyFor(state.items[i]) === state.selectedKey) {
          state.selectedId = state.items[i].id;
          found = true;
          break;
        }
      }
      if (!found) state.selectedKey = null;
    }
    // Keep an open context menu across background directory refreshes unless its target vanished.
    if (state.menuOpen && state.menuTargetKey && !itemByKey(state.menuTargetKey)) hideMenu();
    render();
  };

  window.__livewallDesktopIconsDebug = function () {
    var outItems = [];
    for (var i = 0; i < state.items.length; i++) {
      var it = state.items[i];
      var el = state.grid ? state.grid.querySelector('[data-lw-id="' + it.id + '"]') : null;
      var r = el ? el.getBoundingClientRect() : null;
      var img = el ? el.querySelector('.lw-di-img') : null;
      var label = el ? el.querySelector('.lw-di-label') : null;
      outItems.push({
        id: it.id,
        name: it.name,
        kind: it.kind,
        special: it.special || '',
        path: it.path || '',
        icon_uri: it.icon_uri || '',
        x: r ? Math.round(r.left) : 0,
        y: r ? Math.round(r.top) : 0,
        width: r ? Math.round(r.width) : 0,
        height: r ? Math.round(r.height) : 0,
        hasImage: !!(img && img.complete && img.naturalWidth > 0 && img.style.display !== 'none'),
        label: label ? label.textContent : '',
        selected: !!(el && el.classList.contains('lw-di-selected'))
      });
    }
    var menuItems = [];
    var menuRect = null;
    if (state.menuOpen && state.menu) {
      var mr = state.menu.getBoundingClientRect();
      menuRect = { x: Math.round(mr.left), y: Math.round(mr.top), width: Math.round(mr.width), height: Math.round(mr.height) };
      var buttons = state.menu.querySelectorAll('.lw-di-menu-item');
      for (var k = 0; k < buttons.length; k++) {
        var br = buttons[k].getBoundingClientRect();
        menuItems.push({
          label: buttons[k].firstChild ? buttons[k].firstChild.textContent : buttons[k].textContent,
          x: Math.round(br.left),
          y: Math.round(br.top),
          width: Math.round(br.width),
          height: Math.round(br.height)
        });
      }
    }
    return {
      enabled: state.enabled,
      dir: state.dir,
      inset: state.inset,
      visible: !!(state.root && state.root.parentNode && state.root.style.display !== 'none'),
      count: state.items.length,
      selectedId: state.selectedId,
      menuOpen: state.menuOpen,
      menu: menuRect,
      menuItems: menuItems,
      items: outItems
    };
  };

  document.addEventListener('DOMContentLoaded', function () {
    if (!ensureRoot()) return;
    if (state.pending) {
      var p = state.pending;
      state.pending = null;
      window.__livewallDesktopIconsSet(p[0], p[1]);
      return;
    }
    if (state.enabled) render();
  });

  if (window.MutationObserver) {
    try {
      new MutationObserver(function () {
        if (state.enabled && state.root && !state.root.parentNode && document.body) {
          document.body.appendChild(state.root);
        }
      }).observe(document.documentElement, { childList: true, subtree: true });
    } catch (e) {}
  }
})();
