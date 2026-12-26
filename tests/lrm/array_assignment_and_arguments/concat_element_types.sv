// 10.10: an item that is an unpacked array supplies its elements where their type is assignment
// compatible with the element type of the target; 6.24.1 converts each of them.
module top;
  bit [7:0] bits [2] = '{1, 2};
  logic [7:0] vec [3];
  byte bytes [2] = '{-3, 4};
  int ints [3];
  int wide [2] = '{-5, 70000};
  real x [3];
  shortreal singles [2] = '{1.5, -2.25};
  real d [3];
  int over [2] = '{65537, -1};
  shortint s [3];
  initial begin
    vec = {bits, 8'd7};
    $display("bit to logic: %0d %0d %0d", vec[0], vec[1], vec[2]);
    ints = {bytes, 9};
    $display("byte to int: %0d %0d %0d", ints[0], ints[1], ints[2]);
    x = {wide, 1.5};
    $display("int to real: %0.1f %0.1f %0.1f", x[0], x[1], x[2]);
    d = {singles, 3.5};
    $display("shortreal to real: %0.2f %0.2f %0.2f", d[0], d[1], d[2]);
    s = {over, 16'sd5};
    $display("int to shortint: %0d %0d %0d", s[0], s[1], s[2]);
  end
endmodule
