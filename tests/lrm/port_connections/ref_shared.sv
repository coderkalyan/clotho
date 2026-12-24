// 23.3.3.2: a ref port is a hierarchical reference to the connected variable.
// A write by either side is seen by the next statement, and both may write.
module child(ref int a, ref int b);
  initial begin
    #1 a = 5;
    b = b + 1;
    $display("inside %0d %0d", a, b);
  end
endmodule

module top;
  int v;
  child c(v, v);

  initial begin
    #2 $display("outside %0d", v);
    v = 10;
    $display("written outside %0d %0d", c.a, c.b);
  end
endmodule
