// 11.4.10: an x or z bit in the right operand makes the whole result x, even if
// the left operand is zero.
module t;
  logic [3:0] a = 4'b0110, zero = 4'b0000;
  logic signed [3:0] s = 4'sb1010;
  logic one_x = 1'bx;
  logic [2:0] some_x = 3'b0x1, some_z = 3'b0z0;
  initial begin
    $display("0000 << x: %b", zero << one_x);
    $display("0110 >> 0x1: %b", a >> some_x);
    $display("0110 <<< 0z0: %b", a <<< some_z);
    $display("signed 1010 >>> 0x1: %b", s >>> some_x);
  end
endmodule
