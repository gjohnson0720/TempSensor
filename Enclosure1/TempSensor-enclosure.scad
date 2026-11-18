// ESP32 temperature sensor enclosure. All dimensions in mm.
// Change part to "base", "lid", or "assembly". The lid exports roof-down.
part = "assembly";
board_l = 80.5;
board_w = 22;
board_t = 1.6;
board_x = 5;
board_y = 6;
wall = 2;
floor_t = 2;
board_z = 13;
split_z = 17;
roof_gap = 10;
roof_t = 2;
sensor_divider_x = 49;
usb_w = 14;
usb_y = 17.21;
usb_top = 21.5;
setup_hole = 4.5;
L = board_l+2*board_x;
W = board_w+2*board_y;
pcb_top = board_z+board_t;
H = pcb_top+roof_gap+roof_t;
button_x = board_x+56.5;
button_y = board_y+10.9;

// Boxes use [minimum x, y, z, maximum x, y, z].
base_solids = [
    [0, 0, 0, L, W, split_z],
    [sensor_divider_x, wall, floor_t, sensor_divider_x+1.6, W-wall, board_z-0.7],
    [board_x+27.9-2.4, board_y+9-2.4, floor_t-0.2, board_x+27.9+2.4, board_y+9+2.4, board_z],
    [board_x+64.5-2.4, board_y+18.3-2.4, floor_t-0.2, board_x+64.5+2.4, board_y+18.3+2.4, board_z],
    [21.5, 0, floor_t-0.2, 26.5, 5.4, split_z],
    [63.5, 0, floor_t-0.2, 68.5, 5.4, split_z],
    [21.5, 28.6, floor_t-0.2, 26.5, W, split_z],
    [63.5, 28.6, floor_t-0.2, 68.5, W, split_z],
    [6, 7, floor_t-0.2, 7.4, 27, 4],
    [7, 7, floor_t-0.2, 43, 8.4, 4],
    [7, 27, floor_t-0.2, 43, 28.4, 4],
    [45.5, 7, floor_t-0.2, 46.9, 27, 4]
];

base_voids = [
    [wall, wall, floor_t, L-wall, W-wall, split_z+1],
    [-1, usb_y-usb_w/2, pcb_top-0.5, wall+1, usb_y+usb_w/2, split_z+1],
    [board_x+27.9-0.85, board_y+9-0.85, board_z-5, board_x+27.9+0.85, board_y+9+0.85, board_z+1],
    [board_x+64.5-0.85, board_y+18.3-0.85, board_z-5, board_x+64.5+0.85, board_y+18.3+0.85, board_z+1],
    [23.15, 1.9499999999999997, split_z-6, 24.85, 3.65, split_z+1],
    [65.15, 1.9499999999999997, split_z-6, 66.85, 3.65, split_z+1],
    [23.15, 30.349999999999998, split_z-6, 24.85, 32.05, split_z+1],
    [65.15, 30.349999999999998, split_z-6, 66.85, 32.05, split_z+1]
];

lid_solids = [
    [0, 0, split_z, L, W, H],
    [sensor_divider_x, wall, pcb_top+0.7, sensor_divider_x+1.6, W-wall, H-roof_t+0.3],
    [21.5, 0, split_z, 26.5, 5.4, H],
    [63.5, 0, split_z, 68.5, 5.4, H],
    [21.5, 28.6, split_z, 26.5, W, H],
    [63.5, 28.6, split_z, 68.5, W, H]
];

lid_voids = [
    [wall, wall, split_z-1, L-wall, W-wall, H-roof_t],
    [-1, usb_y-usb_w/2, split_z-1, wall+1, usb_y+usb_w/2, usb_top],
    [button_x-setup_hole/2, button_y-setup_hole/2, H-roof_t-0.5, button_x+setup_hole/2, button_y+setup_hole/2, H+1],
    [74, 9, H-roof_t-1, 75.5, 25, H+1],
    [77, 9, H-roof_t-1, 78.5, 25, H+1],
    [80, 9, H-roof_t-1, 81.5, 25, H+1],
    [83, 9, H-roof_t-1, 84.5, 25, H+1],
    [86, 9, H-roof_t-1, 87.5, 25, H+1],
    [22.85, 1.65, split_z-1, 25.15, 3.9499999999999997, H+1],
    [64.85, 1.65, split_z-1, 67.15, 3.9499999999999997, H+1],
    [22.85, 30.05, split_z-1, 25.15, 32.35, H+1],
    [64.85, 30.05, split_z-1, 67.15, 32.35, H+1]
];

module boxes(items) {
    for (b = items)
        translate([b[0], b[1], b[2]])
            cube([b[3]-b[0], b[4]-b[1], b[5]-b[2]]);
}

module enclosure_piece(solids, voids) {
    difference() {
        union() { boxes(solids); }
        union() { boxes(voids); }
    }
}

module base() {
    union() {
        enclosure_piece(base_solids, base_voids);
        boxes([[sensor_divider_x, wall-0.2, floor_t-0.2,
                sensor_divider_x+1.6, W-wall+0.2, board_z-0.7]]);
    }
}
module lid() {
    union() {
        enclosure_piece(lid_solids, lid_voids);
        boxes([[sensor_divider_x, wall-0.2, pcb_top+0.7,
                sensor_divider_x+1.6, W-wall+0.2, H-roof_t+0.3]]);
    }
}

if (part == "base") base();
else if (part == "lid") translate([0,W,H]) rotate([180,0,0]) lid();
else {
    color("SlateGray") base();
    color("LightGray") translate([0,0,5]) lid();
}
