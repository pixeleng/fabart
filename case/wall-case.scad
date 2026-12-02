use <lib/CMSL.scad>

part = "bezel";
$fn = 48;

width = 190;
height = 133;
radius = 4;
wall = 2.4;
bezel_depth = 6;
face = 2;
back_depth = 18;
back_floor = 3.2;

panel = [170.2, 111.2];
panel_clearance = 0.8;
window = [164.8, 99.6];
window_offset = 3.1; // Active area is shifted away from the ribbon cable.
screws_x = 89;
screws_y = 60;

// Seeed EE04 v1.2 mounting holes, with the 24-pin connector centered in X.
bottom_edge = -height / 2;
pcb_edge = bottom_edge + 1.5;
pcb_standoff = 5.5;
pcb_thickness = 1.6;
usb_x = -15.7;
battery_switch_x = 39.57;

module cut_rectangle(size, y, z, depth) {
    translate([-size[0] / 2, y - size[1] / 2, z])
        cube([size[0], size[1], depth]);
}

module corners() {
    for (x = [-screws_x, screws_x], y = [-screws_y, screws_y])
        translate([x, y, 0]) children();
}

module pcb_mounts() {
    for (x = [-27.53, 47.37], y = [2.47, 38.68])
        translate([x, pcb_edge + y, 0]) children();
}

module bezel() {
    difference() {
        linear_extrude(bezel_depth)
            CMRoundSquare([width, height], r = radius, center = true);
        cut_rectangle(window, window_offset, -0.1, bezel_depth + 0.2);
        cut_rectangle(panel + [panel_clearance, panel_clearance], 0, face, bezel_depth);
        translate([-17, -height / 2 + wall, face])
            cube([34, 15, bezel_depth]);
        corners() translate([0, 0, bezel_depth + 0.1]) CMInsertM3(l = 5);
        // The front faces the print bed, so the lettering is mirrored in model coordinates.
        for (line = [
            [-53, "Transitous data sources: transitous.org/sources/"],
            [-60, "© OpenStreetMap contributors · openstreetmap.org/copyright"]
        ])
            translate([0, line[0], -0.1])
                linear_extrude(0.7)
                    mirror([1, 0, 0])
                        text(line[1], size = 3.2, font = "Nimbus Sans:style=Bold",
                             halign = "center", valign = "center");
    }
}

module wall_keyhole() {
    translate([0, 0, -0.1]) {
        cylinder(d = 8.5, h = back_floor + 0.2);
        hull() {
            cylinder(d = 4.6, h = back_floor + 0.2);
            translate([0, 9, 0]) cylinder(d = 4.6, h = back_floor + 0.2);
        }
    }
}

module back() {
    difference() {
        union() {
            difference() {
                linear_extrude(back_depth)
                    CMRoundSquare([width, height], r = radius, center = true);
                translate([0, 0, back_floor])
                    linear_extrude(back_depth)
                        difference() {
                            CMRoundSquare([width - 2 * wall, height - 2 * wall],
                                          r = radius - wall, center = true);
                            for (x = [-1, 1], y = [-1, 1])
                                translate([x * screws_x, y * screws_y])
                                    hull() {
                                        circle(d = 9);
                                        translate([3 * x, 3 * y]) square(8, center = true);
                                    }
                        }
            }
            pcb_mounts() cylinder(d = 6.5, h = back_floor + pcb_standoff);
        }
        corners() translate([0, 0, -0.1]) {
            cylinder(d = 3.4, h = back_depth + 0.2);
            cylinder(d = 6.5, h = 2.7);
        }
        pcb_mounts() translate([0, 0, back_floor + pcb_standoff + 0.1])
            CMInsertM2(l = 4.6);
        for (x = [-57, 57]) translate([x, 42, 0]) wall_keyhole();
        // Recess the PCB edge into the wall while leaving an outer skin.
        translate([-31, bottom_edge + 1.2, back_floor + pcb_standoff])
            cube([82, wall, pcb_thickness + 0.3]);
        // Open at the top so the access slot needs no supports.
        translate([usb_x - 5.5, bottom_edge - 0.1, 10.1])
            cube([11.1, wall + 0.2, back_depth]);
        translate([usb_x + 5.5, bottom_edge - 0.1, 10.5])
            cube([battery_switch_x + 6 - usb_x - 5.5, wall + 0.2, back_depth]);
    }
}

assert(part == "bezel" || part == "back");
if (part == "bezel") bezel();
if (part == "back") back();
