ESP32 temperature sensor enclosure

The assembled case is 90.5 x 34 x 26.6 mm, based on the 80.5 x 22 mm
KiCad carrier. Both STLs use millimeters and are oriented for printing.
The base prints floor-down and the lid prints exterior face-down.
Start with 0.2 mm layers and three perimeters. Check the slicer preview
for the short bridge above the USB opening in the lid.

Assembly
1. Seat the carrier on the two standoffs. Start with two M2 x 4 mm
   screws in the printed pilots. Use light torque.
2. The 38.1 x 18.6 mm battery rail space is intended for the 37 x
   17.5 x 8.2 mm Adafruit 3898 pack. Secure it with removable foam tape
   or a strap. Keep the connector and wires clear of the screw pilots.
   The 62 x 34 mm Adafruit 258 pack requires a larger enclosure.
3. Test the USB-C cable through the 14 mm wide opening. The plug body
   must enter the enclosure opening to reach the recessed connector.
4. Install the lid using four M2 x 14 mm screws in the printed pilots.
   The square setup access hole aligns with SW1. Press the recessed
   switch with a slim nonconductive tool.

The vent slots sit above the BME280 end. The divider has clearance
above and below the carrier, so there is still airflow across it.
Keep at least a few millimeters of open air above the vents.

The lid gives 10 mm of clearance above the PCB. This is for the
soldered breakout configuration. Measure your complete stack height
and change roof_gap if you install the optional removable socket.
The USB plug envelope, battery wiring, screw fit, and assembly have
not been checked with a physical print.

Editing
Open TempSensor-enclosure.scad in OpenSCAD. Change dimensions near
the top. Use part = "assembly" for an exploded view, or choose "base"
or "lid", render with F6, and use File > Export > Export as STL.
