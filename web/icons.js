const paths = {
  layers: 'M2 7l10-5 10 5-10 5z M2 12l10 5 10-5 M2 17l10 5 10-5',
  cross: 'M6 6l12 12M18 6L6 18',
  down: 'M6 9l6 6 6-6',
  upload: 'M12 16V3M6 9l6-6 6 6M3 15v5h18v-5',
  camera:
    'M9 5l1-2h4l1 2h4a3 3 0 013 3v10a2 2 0 01-2 2H4a2 2 0 01-2-2V8a3 3 0 013-3z M16 12.5a4 4 0 11-8 0 4 4 0 018 0Z',
  pin: 'M13 20H5a2 2 0 01-2-2V6a2 2 0 012-2h9 M9 15l1-4L19 2l3 3-9 9z M17 4l3 3 M17 19h6 M20 16v6',
  expand: 'M8 4H4v4m12-4h4v4M4 16v4h4m12-4v4h-4',
  collapse: 'M4 8h4V4m8 0v4h4M8 20v-4H4m16 0h-4v4',
  grid: 'M4 3.5h5.5v6H3.5V4zm11 0h5.5v6h-6V4zM4 14.5h5.5v6h-6V15zm11 0h5.5v6h-6V15z',
  rotate: 'M21 8a10 10 0 00-18-1 M3 2v6h6 M3 16a10 10 0 0018 1m0 5v-6h-6',
  repeat: 'M4 9a8 8 0 0115-2l2 3m0-6v6h-6M20 15a8 8 0 01-15 2l-2-3m0 6v-6h6',
  reset: 'M3 4v6h6M3 10a9 9 0 119 11 9 9 0 01-7.6-4',
  left: 'M14.5 5l-7 7 7 7',
  right: 'M9.5 5l7 7-7 7',
  play: 'M6 4q0-2 2-.9l13 8q1.3.9 0 1.8l-13 8Q6 22 6 20Z',
  pause: 'M6 4h3.6v16H6zM14.4 4H18v16h-3.6z',
  gauge:
    'M3.9 18a10 10 0 1116.2 0z M12 14l4.5-6M13.1 14A1.1 1.1 0 1111 14a1.1 1.1 0 012.1 0Z M6 11l1 .5M12 6v1M17 11.5l1-.5',
  transmission: 'M5 6v12M12 6v12M19 6v3a3 3 0 01-3 3H5 M3 4h4M10 4h4M17 4h4M3 20h4M10 20h4',
  soc: 'M5 19 19 5 M9 6.5a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0 M20 17.5a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0',
  km: 'M8 3 3 21M16 3l5 18M12 3v3M12 10v4M12 18v3',
  bolt: 'M13 2 3 14h8L10 22l11-13h-9Z',
  layout: 'M5 3h14a2 2 0 012 2v14a2 2 0 01-2 2H5a2 2 0 01-2-2V5a2 2 0 012-2ZM3 14h18M12 14v7',
  compass: 'M22 12A10 10 0 112 12a10 10 0 0120 0ZM7 17l3-7 7-3-3 7z',
  waves: 'M2 12h4l3-8 5 16 3-8h5',
  lateral: 'M2 12h20M7 7l-5 5 5 5M17 7l5 5-5 5',
  forwardG: 'M12 2v20M7 7l5-5 5 5M7 17l5 5 5-5',
  tire: 'M6 4a12 12 0 00-1 15h14a12 12 0 00-1-15M12 7v5m0 3v.2M8 19v2m8-2v2',
  door: 'M3 12l6-8h10a2 2 0 012 2v14H3zM3 12h18m-7 3h3',
  thermo: 'M9 13V5a3 3 0 016 0v8a5 5 0 11-6 0ZM12 8v9M18 5h3M18 9h2',
  heater: 'M5 21c5-6-5-9 1-17M12 21c5-6-5-9 1-17M19 21c5-6-5-9 1-17',
  copy: 'M9 9h12v12H9zM5 15H3V3h12v2',
  trash: 'M3 6h18M9 6V3h6v3M5 6l1.5 15h11L19 6M10 10v7M14 10v7',
  pointer: 'M4 3l4 18 4-7 7-4z M13 14l6 7M12 1v2m6-1-2 3m4 2 3-1',
  close: 'M6 6l12 12M18 6 6 18',
  check: 'M4 12l5 5L20 6',
};
const icon = (name, size = 18) =>
  '<svg aria-hidden="true" width="' +
  size +
  '" height="' +
  size +
  '" viewBox="0 0 24 24" fill="' +
  (['play', 'pause'].includes(name) ? 'currentColor' : 'none') +
  '" stroke="currentColor" stroke-width="' +
  (['play', 'pause'].includes(name) ? 0 : 1.75) +
  '" stroke-linecap="round" stroke-linejoin="round"><path d="' +
  paths[name] +
  '"/></svg>';
const $ = (id) => document.getElementById(id),
  all = (selector) => [...document.querySelectorAll(selector)];
all('[data-i]').forEach((el) => (el.innerHTML = icon(el.dataset.i)));
