// 11.3.6, by a ruling: a declaration in a module is not within a procedural statement, so its
// initializer cannot contain an assignment, although 10.5 calls it a kind of procedural assignment.
module top;
  int y, z;
  int x = (y = 3);
  initial begin
    static int s = (z = 5);
    automatic int a = (y = 4);
    $display("static s=%0d z=%0d", s, z);
    $display("automatic a=%0d y=%0d", a, y);
  end
endmodule
