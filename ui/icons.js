/*
 * FS Camera Studio - simple aviation SVG icons, optimized for compact controls.
 * 24x24 viewBox, stroke = currentColor, stroke-width 2, round caps/joins, no fill.
 * icon(name) > <svg> element; hydrateIcons(root) replaces <i data-icon="name"> placeholders.
 * Uses only DOM Level 2 calls (setAttribute/appendChild/replaceChild) so it runs in Coherent GT.
 */
(function (root) {
  'use strict';

  const P = d => ['path', { d }];
  const C = (cx, cy, r) => ['circle', { cx, cy, r }];
  const R = (x, y, width, height, rx) => ['rect', { x, y, width, height, rx }];
  const dot = (x, y) => P('M' + x + ' ' + y + 'h.01');

  const ICONS = {
    'view-runway': [P('M7 3H17L21 21H3ZM12 5V8M12 11V14M12 17V20')],
    'view-gate': [P('M3 21V7H12V21M6 10H9M6 14H9M12 10H20V15H16V18M3 21H14')],
    'view-apron': [R(3,3,18,18,2), P('M12 6V18M7 13L12 10L17 13M9 18H15')],
    'view-taxiway': [P('M3 3H9V10L21 17V22L6 13H3ZM6 4V10L19 19')],
    'view-tower': [P('M9 21V12H15V21M7 12L4 5H20L17 12ZM12 2V5M4 8H20M6 21H18')],
    'view-move-horizontal': [P('M3 12H21M7 8L3 12L7 16M17 8L21 12L17 16')],
    'view-move-vertical': [P('M12 3V21M8 7L12 3L16 7M8 17L12 21L16 17')],
    'view-move-depth': [P('M4 20L20 4M13 4H20V11M4 13V20H11')],
    'view-pitch': [P('M5 12H18M15 4A9 9 0 0 1 15 20M15 4L20 5M15 4L16 9')],
    'view-yaw': [P('M3 9A10 10 0 0 1 21 9M3 9V4M3 9H8'), P('M12 11L8 20H16Z')],
    'view-roll': [C(12,13,6), P('M7 13H17M12 8V18M3 7A11 11 0 0 1 20 4M20 4V9H15')],
    save: [P('M4 3H17L21 7V21H3V3ZM7 3V9H16V3M7 21V14H17V21')],
    paste: [R(5,5,14,16,2), R(9,2,6,5,1), P('M9 12H15M9 16H15')],
    mouse: [R(6,2,12,20,6), P('M12 3V9')],
    'head-tracking': [C(12,8,4), P('M5 21V18A7 7 0 0 1 19 18V21M3 5L1 8L3 11M21 5L23 8L21 11')],
    'aircraft-tracking': [C(12,12,9), P('M12 6V18M7 13L12 10L17 13M9 18H15')],
    'auto-switch': [P('M3 7H20L16 3M20 7L16 11M21 17H4L8 13M4 17L8 21')],

    'grip-vertical': [C(8,5,1),C(16,5,1),C(8,12,1),C(16,12,1),C(8,19,1),C(16,19,1)],
    'view-cockpit': [P('M3 18V10Q12 2 21 10V18ZM3 12H21M12 6V12'), C(8,16,1), C(16,16,1)],
    'view-instrument': [R(3,4,18,16,2), C(9,12,3), P('M9 12L10 10M15 9H18M15 13H18M15 16H18')],
    'view-controls': [P('M5 20V8M12 20V4M19 20V10'), C(5,6,2), C(12,3,2), C(19,8,2)],
    'view-seat': [P('M6 3H10L12 13H19V18H8L6 3ZM9 18V21M18 18V21')],
    'view-wing': [P('M3 17L20 5L17 16L3 19ZM12 11L13 17')],
    'view-tail': [P('M12 3V20M12 9L4 16H20ZM9 20H15')],
    'view-front': [P('M3 13H21M12 5V19M8 19H16'), C(12,12,3)],
    'view-orbit': [C(12,12,3), P('M20 8A9 9 0 1 0 20 16M20 3V8H15')],
    'view-walkaround': [C(13,4.5,2), P('M10 21L12 15L9.5 12.5L11 8L15 10.5L18 11.5M12 15L15 18L15.5 21M11 8L7.5 10.5L6.5 13.5')],
    'view-flyby': [P('M10 12.5L21 5L18 19L14 15ZM14 15L21 5M2 9H6M3 13H7M2 17H9')],
    'view-cinematic': [R(3,9,12,10,2), C(6.5,5.5,2.5), C(12,5.5,2.5), P('M15 12L21 9V19L15 16')],
    'view-spotting': [C(6.5,16.5,3.5), C(17.5,16.5,3.5), P('M3.5 15L6 5H9.5L10 15M20.5 15L18 5H14.5L14 15M10 13H14')],
    'view-window': [R(5,3,14,18,5), P('M5 12H19M12 3V21')],
    'view-wheel': [C(12,16,5), C(12,16,1), P('M12 11V3M8 3H16')],
    'view-drone': [C(5,5,2.5), C(19,5,2.5), C(5,19,2.5), C(19,19,2.5), R(9.5,9.5,5,5,1), P('M7 7L9.5 9.5M17 7L14.5 9.5M7 17L9.5 14.5M17 17L14.5 14.5')],
    'view-overhead': [P('M3 4H21L18 14H6ZM9 8V10M12 8V10M15 8V10M12 21V17M9.5 19.5L12 17L14.5 19.5')],
    'view-pedestal': [P('M5 14H19L21 20H3ZM9 14V8M15 14V4M6.5 8H11.5M12.5 4H17.5')],
    'view-fms': [R(4,2,16,20,2), R(7.5,5.5,9,5,1), dot(8,15), dot(12,15), dot(16,15), dot(8,18.5), dot(12,18.5), dot(16,18.5)],
    'view-navigation': [C(12,12,9), P('M16.5 7.5L13.8 13.8L7.5 16.5L10.2 10.2Z')],
    'view-engineer': [R(3,3,18,18,2), C(8.5,8.5,2), C(15.5,8.5,2), P('M8 14V17M12 14V17M16 14V17')],
    'view-main-deck': [C(12,12,9), P('M3 12H21M9 15L12 18L15 15')],
    'view-upper-deck': [C(12,12,9), P('M3 12H21M9 9L12 6L15 9')],
    'view-presets': [P('M5 3H19V21L12 17L5 21ZM12 6.5V13.5M8.5 11L12 8.5L15.5 11')],
    'view-motion': [P('M4.5 7A9 9 0 0 1 19.5 7V3M19.5 17A9 9 0 0 1 4.5 17V21M12 7.5V16.5M7.5 13L12 10.5L16.5 13')],
    'view-taxi-sign': [R(2,4,20,11,1), P('M7 15V21M17 15V21M7 9.5H16M13.5 7L16 9.5L13.5 12')],
    'view-engine': [C(12,12,9), C(12,12,2.5), P('M12 9.5V3M12 14.5V21M14.2 10.7L19.8 7.5M9.8 13.3L4.2 16.5M14.2 13.3L19.8 16.5M9.8 10.7L4.2 7.5')],
    aperture: [C(12, 12, 9.5), P('M15.64 14.1 6.22 19.54M12 16.2 2.58 10.76M8.36 14.1V3.22M8.36 9.9l9.42-5.44M12 7.8l9.42 5.44M15.64 9.9v10.88')],
    plane: [P('M12 2.5c.9 0 1.5 1 1.5 2.2v4.8l7.5 4.5v2l-7.5-2.2V18l2.5 2v1.5L12 20.6l-4 .9V20l2.5-2v-4.2L3 16v-2l7.5-4.5V4.7c0-1.2.6-2.2 1.5-2.2z')],
    map: [P('M3 6.5 9 4l6 2.5L21 4v13.5L15 20l-6-2.5L3 20z'), P('M9 4v13.5M15 6.5V20')],
    'cloud-sun': [P('M12 2.5v1.5M5.6 5.1l1.1 1.1M3 11.5h1.5M18.4 5.1l-1.1 1.1'), P('M8 11a4 4 0 0 1 7.6-1.7'), P('M9.5 21h8a3.5 3.5 0 0 0 0-7h-.6a5 5 0 0 0-9.4 1.6A2.8 2.8 0 0 0 9.5 21z')],
    layers: [P('m12 3 9 4.5-9 4.5-9-4.5z'), P('m3 12 9 4.5 9-4.5'), P('m3 16.5 9 4.5 9-4.5')],
    'chevron-down': [P('m6 9 6 6 6-6')],
    'chevron-up': [P('m6 15 6-6 6 6')],
    'chevron-left': [P('m15 6-6 6 6 6')],
    'chevron-right': [P('m9 6 6 6-6 6')],
    'panel-bottom': [R(3, 3.5, 18, 17, 2.5), P('M3 15h18')],
    x: [P('M6 6l12 12M18 6 6 18')],
    camera: [P('M4 7.5h3l1.6-2.5h6.8L17 7.5h3a1.5 1.5 0 0 1 1.5 1.5v9a1.5 1.5 0 0 1-1.5 1.5H4A1.5 1.5 0 0 1 2.5 18V9A1.5 1.5 0 0 1 4 7.5z'), C(12, 13, 3.5)],
    keyboard: [R(2.5, 5.5, 19, 13, 2), dot(6.5, 9.5), dot(10, 9.5), dot(14, 9.5), dot(17.5, 9.5), dot(6.5, 12.5), dot(17.5, 12.5), P('M10 12.5h4M8 15.5h8')],
    'folder-open': [P('M3.5 19V6a1.5 1.5 0 0 1 1.5-1.5h4l2 2.5h6.5A1.5 1.5 0 0 1 19 8.5V10'), P('M3.5 19 6.2 11.4a1.5 1.5 0 0 1 1.4-1h13a1 1 0 0 1 .95 1.3L19.3 19z')],
    'settings-2': [P('M4 7h9M17 7h3M4 17h3M11 17h9'), C(15, 7, 2), C(9, 17, 2)],
    'list-tree': [P('M4 4.5h7M7 4.5v12.5h4M7 11h4M15 11h6M15 17h6M15 4.5h6')],
    plus: [P('M12 5v14M5 12h14')],
    minus: [P('M5 12h14')],
    search: [C(10.5, 10.5, 6.5), P('m15.5 15.5 4.5 4.5')],
    star: [P('M12 3l2.47 6.2 6.66.43-5.14 4.27 1.65 6.47L12 16.8l-5.64 3.57 1.65-6.47-5.14-4.27 6.66-.43z')],
    ellipsis: [C(5.5, 12, 1.2), C(12, 12, 1.2), C(18.5, 12, 1.2)],
    'rotate-ccw': [P('M4 12a8 8 0 1 0 2.4-5.7L4 8.5'), P('M4 3.5v5h5')],
    crosshair: [C(12, 12, 8.5), P('M12 3.5v4M12 16.5v4M3.5 12h4M16.5 12h4')],
    zap: [P('M13.5 2.5 4.5 13.5h7l-1 8 9-11h-7z')],
    'move-right': [P('M3 12h16.5'), P('m15.5 8 4 4-4 4')],
    spline: [P('M7 18c6 0 4-12 10-12'), C(5, 18, 2), C(19, 6, 2)],
    play: [P('M7.5 4.8v14.4a.8.8 0 0 0 1.2.7l11-7.2a.8.8 0 0 0 0-1.4l-11-7.2a.8.8 0 0 0-1.2.7z')],
    'circle-stop': [C(12, 12, 9.5), R(9, 9, 6, 6, 1)],
    check: [P('M5 12.5 9.5 17 19 7.5')],
    'check-circle-2': [C(12, 12, 9.5), P('m8 12.4 2.8 2.8 5.7-5.9')],
    pin: [P('M9 3h6M10 3v6l-3.5 4.2h11L14 9V3M12 13.2V21')],
    'pop-out': [P('M14 3H21V10M21 3L11 13'), P('M19 14V19A2 2 0 0 1 17 21H5A2 2 0 0 1 3 19V7A2 2 0 0 1 5 5H10')],
    'pop-in': [R(3, 3, 18, 18, 2), P('M17 7L10 14M10 9V14H15')],
    'panel-top-open': [R(3, 3.5, 18, 17, 2.5), P('M3 9h18'), P('m9 15.5 3-3 3 3')],
    'map-pin': [P('M12 21.5s-7-6.1-7-11.5a7 7 0 0 1 14 0c0 5.4-7 11.5-7 11.5z'), C(12, 10, 2.5)],
    download: [P('M12 3.5v11'), P('m7.5 10.5 4.5 4.5 4.5-4.5'), P('M4 16.5v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2')],
    upload: [P('M12 15V4'), P('m7.5 8.5 4.5-4.5 4.5 4.5'), P('M4 16.5v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2')],
    history: [P('M3.5 12a8.5 8.5 0 1 0 2.5-6L3.5 8.5'), P('M3.5 4v4.5H8'), P('M12 8v4.5l3 2')],
    pencil: [P('M15.5 4.5l4 4L8 20H4v-4z'), P('m13.5 6.5 4 4')],
    copy: [R(8.5, 8.5, 12, 12, 2), P('M15.5 8.5v-3a2 2 0 0 0-2-2h-8a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h3')],
    'arrow-up': [P('M12 19.5v-15'), P('m5.5 11 6.5-6.5 6.5 6.5')],
    'arrow-down': [P('M12 4.5v15'), P('m5.5 13 6.5 6.5 6.5-6.5')],
    'folder-input': [P('M3 9V6a1.5 1.5 0 0 1 1.5-1.5h4l2 2.5h9A1.5 1.5 0 0 1 21 8.5v10a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 18.5V17'), P('M2 13h10'), P('m9 10 3 3-3 3')],
    'folder-plus': [P('M4.5 20h15a1.5 1.5 0 0 0 1.5-1.5v-10A1.5 1.5 0 0 0 19.5 7h-9l-2-2.5h-4A1.5 1.5 0 0 0 3 6v12.5A1.5 1.5 0 0 0 4.5 20z'), P('M12 10.5v6M9 13.5h6')],
    'trash-2': [P('M4 6.5h16M9 6.5v-2h6v2'), P('m6 6.5 1 13a1.5 1.5 0 0 0 1.5 1.5h7a1.5 1.5 0 0 0 1.5-1.5l1-13'), P('M10 11v6M14 11v6')],
    'alert-triangle': [P('M10.3 4.2 2.6 17.5a2 2 0 0 0 1.7 3h15.4a2 2 0 0 0 1.7-3L13.7 4.2a2 2 0 0 0-3.4 0z'), P('M12 9.5v4'), dot(12, 17)],
    plug: [P('M9 2.5v5M15 2.5v5'), P('M6 7.5h12v3a6 6 0 0 1-12 0z'), P('M12 16.5v5')],
    info: [C(12, 12, 9.5), P('M12 11v5.5'), dot(12, 7.8)],
    radio: [C(12, 12, 2), P('M7.8 16.2a6 6 0 0 1 0-8.4M16.2 7.8a6 6 0 0 1 0 8.4M5 19a10 10 0 0 1 0-14M19 5a10 10 0 0 1 0 14')],
  };

  const SVG_NS = 'http://www.w3.org/2000/svg';

  const PICKER_NAMES = ["camera", "view-cockpit", "view-instrument", "view-controls", "view-seat", "view-window", "view-overhead", "view-pedestal", "view-fms", "view-navigation", "view-engineer", "view-main-deck", "view-upper-deck", "view-presets", "view-front", "plane", "view-wing", "view-tail", "view-wheel", "view-engine", "view-motion", "view-orbit", "view-walkaround", "view-flyby", "view-cinematic", "view-spotting", "view-runway", "view-gate", "view-apron", "view-taxiway", "view-taxi-sign", "view-tower", "map-pin", "view-move-horizontal", "view-move-vertical", "view-move-depth", "view-pitch", "view-yaw", "view-roll", "save", "copy", "paste", "rotate-ccw", "plus", "star", "keyboard", "mouse", "head-tracking", "aircraft-tracking", "auto-switch", "settings-2"];
  // SVGs inherit the exact camera/category color and remain sharp at mini-panel sizes.
  function tint(svg, color) { if(svg)svg.style.color=color || ''; }

  function icon(name, className) {
    const svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('width', '24');
    svg.setAttribute('height', '24');
    svg.setAttribute('fill', 'none');
    svg.setAttribute('stroke', 'currentColor');
    svg.setAttribute('stroke-width', '2');
    svg.setAttribute('stroke-linecap', 'round');
    svg.setAttribute('stroke-linejoin', 'round');
    svg.setAttribute('aria-hidden', 'true');
    svg.setAttribute('focusable', 'false');
    svg.setAttribute('class', 'mc-icon' + (className ? ' ' + className : ''));
    svg.setAttribute('data-icon', name);
    const shapes = ICONS[name];
    if (!shapes) {
      if (root.console) console.warn('Unknown icon: ' + name);
      return svg;
    }
    for (let i = 0; i < shapes.length; i++) {
      const el = document.createElementNS(SVG_NS, shapes[i][0]);
      const attrs = shapes[i][1];
      Object.keys(attrs).forEach(key => el.setAttribute(key, String(attrs[key])));
      svg.appendChild(el);
    }
    return svg;
  }

  /** Replace every <i data-icon="name"> inside scope with its SVG (keeps id and class). */
  function hydrateIcons(scope) {
    const list = (scope || document).querySelectorAll('i[data-icon]');
    for (let i = 0; i < list.length; i++) {
      const placeholder = list[i];
      const svg = icon(placeholder.getAttribute('data-icon'), placeholder.className);
      if (placeholder.id) svg.id = placeholder.id;
      placeholder.parentNode.replaceChild(svg, placeholder);
    }
  }

  root.FSCIcons = { icon, hydrateIcons, tint, pickerNames: PICKER_NAMES, names: Object.keys(ICONS) };
})(typeof globalThis !== 'undefined' ? globalThis : window);
