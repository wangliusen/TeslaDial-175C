// Mechanical dimensions in mm. The shell is outside every face's 466 px surface.
const screenFraction = 43.76 / 55;
const housing = $('housing');

async function prepareHousing() {
  device.style.setProperty('--screen-size', 100 * screenFraction + '%');
  const photo = $('frontReference');
  await photo.decode();
  const g = housing.getContext('2d');
  // Front view in the supplied 2262 × 1992 reference. The two polished
  // buttons stand just proud of the circular profile. Keep both in the mask.
  const r = housing.width / 2;
  const rad = (a) => ((a - 90) * Math.PI) / 180;
  g.save();
  g.translate(r, r);
  g.beginPath();
  g.arc(0, 0, r, rad(38), rad(39));
  g.arc(0, 0, 769, rad(39.2), rad(56.6));
  g.arc(0, 0, r, rad(57.3), rad(122.4));
  g.arc(0, 0, 770, rad(123.2), rad(133.2));
  g.arc(0, 0, r, rad(133.9), rad(398));
  g.closePath();
  g.clip();
  g.drawImage(photo, -1156, -1019);
  // Cover the stock wallpaper completely, including the antialiased edge.
  g.beginPath();
  g.arc(0, 0, 622, 0, 2 * Math.PI);
  g.fillStyle = '#000';
  g.fill();
  g.restore();
}

// Composite thumbnails and annotations from the same two independent layers.
// The main view uses CSS rotation, so G-force frames never redraw the housing.
function drawDevice(c, source, x, y, size, degrees = 0, brightness = 75) {
  const side = size * screenFraction;
  c.save();
  c.translate(x, y);
  c.rotate((degrees * Math.PI) / 180);
  c.imageSmoothingQuality = 'high';
  c.drawImage(housing, -size / 2, -size / 2, size, size);
  c.beginPath();
  c.arc(0, 0, side / 2, 0, Math.PI * 2);
  c.clip();
  if (brightness !== 75) c.filter = 'brightness(' + brightness / 75 + ')';
  c.drawImage(source, -side / 2, -side / 2, side, side);
  c.restore();
}

function drawThumbnail(canvas, source) {
  const c = canvas.getContext('2d');
  c.clearRect(0, 0, canvas.width, canvas.height);
  drawDevice(c, source, canvas.width / 2, canvas.height / 2, canvas.width);
}
