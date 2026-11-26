/*
 * CMSL - The chrissx Media SCAD library
 * Copyright 2021-2024 chrissx Media, Pixel Häußler
 * For licensing information please refer to the 2nd version of the GNU General
 * Public License, as found in the repository you should have obtained this file
 * from, at <https://github.com/pixelcmtd/models/tree/master/LICENSE>.
 */

// Modules from https://github.com/pixelcmtd/models/blob/3e18f9fcf16d5eaba5b4ed31a8ad2756302ce323/lib/CMSL.scad

module CMRoundSquare(size=1, r=0.25, center=false) {
  size = is_num(size) ? [size, size] : size;
  center = is_bool(center) ? [center, center] : center;
  translate([center.x ? -size.x/2 : 0, center.y ? -size.y/2 : 0])
    if(r == 0)
      square(size);
    else
      hull()
      for(p = [[r, r],
          [r, size.y - r],
          [size.x - r, r],
          [size.x - r, size.y - r]])
        translate(p)
            circle(r=r);
}

module CMInsert(l, d, o) {
  translate([0, 0, o == undef ? -l : o])
    cylinder(l, d=d);
}
module CMInsertM2(l=5.0, o) { CMInsert(l, 3.2, o); }
/// also works for M2.5
module CMInsertM3(l=6.7, o) { CMInsert(l, 4.0, o); }
