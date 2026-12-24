// 10.6.2, 23.3.3.2: a variable connected to an output port is driven by a
// continuous assignment. A force on it is legal and leaves the port alone, and
// the release reestablishes the port as its driver.
module child(input var int i, output int o);
  assign o = i;
endmodule

module top;
  int i = 1;
  int v;
  child c(i, v);

  initial begin
    #1 $display("before %0d", v);
    force v = 2;
    #1 $display("forced %0d, port %0d", v, c.o);
    i = 3;
    #1 $display("source changed %0d, port %0d", v, c.o);
    release v;
    #1 $display("released %0d", v);
  end
endmodule
