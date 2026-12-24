// 11.8.4: a signed operand whose sign bit is x or z is extended with x or z;
// an unsigned one is extended with zeros.
module test;
  logic signed [3:0] sx = 4'bx001, sz = 4'bz001;
  logic        [3:0] ux = 4'bx001, uz = 4'bz001;
  logic [7:0] r;
  initial begin
    r = sx;
    $display("signed x: %b", r);
    r = sz;
    $display("signed z: %b", r);
    r = ux;
    $display("unsigned x: %b", r);
    r = uz;
    $display("unsigned z: %b", r);
    r = $signed(uz);
    $display("$signed z: %b", r);
  end
endmodule
