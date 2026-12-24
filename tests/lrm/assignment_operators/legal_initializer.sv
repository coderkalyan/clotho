// 11.3.6, by a ruling: a declaration in a block is within a procedural statement, so its
// initializer can contain an assignment, also when the variable is static.
module top;
  int y, z;
  int x = 3;
  initial begin
    static int s = (z = 5);
    automatic int a = (y = 4);
    $display("static s=%0d z=%0d", s, z);
    $display("automatic a=%0d y=%0d", a, y);
  end
endmodule
