// 9.2.2.2, 6.5: a force is neither a continuous nor a procedural assignment, so
// another process may force a variable that always_comb assigns.
module top;
  int a = 3;
  int y;

  always_comb y = a;

  initial begin
    #1 force y = 9;
    #1 $display("forced: y=%0d", y);
    release y;
    a = 4;
    #1 $display("released: y=%0d", y);
  end
endmodule
