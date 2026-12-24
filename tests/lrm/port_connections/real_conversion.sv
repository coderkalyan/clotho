// 23.3.3, 23.3.3.8: a port joins assignment-compatible types, converting the
// value as an assignment does.
module child(input var int i, input var real r, output real o);
  initial o = -1.5;
endmodule

module top;
  real x = 2.5;
  int a = 7, b = 2;
  int v;
  child c(x, a / b, v);

  initial begin
    #1 $display("real to int port %0d", c.i);
    $display("int to real port %0.1f", c.r);
    $display("real port to int %0d", v);
  end
endmodule
