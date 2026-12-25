// 10.6.2, 23.3.3: a released output variable written by a procedure keeps the
// forced value until the next assignment, unlike a net, and so does the variable
// its port drives.
module child(input var int d, output int o);
  always @(d) o = d;
endmodule

module top;
  int d = 0;
  int v;
  child c(d, v);

  initial begin
    #1 d = 1;
    #1 $display("before: port %0d outside %0d", c.o, v);
    force c.o = 2;
    #1 $display("forced: port %0d outside %0d", c.o, v);
    d = 3;
    #1 $display("source changed: port %0d outside %0d", c.o, v);
    release c.o;
    #1 $display("released: port %0d outside %0d", c.o, v);
    d = 4;
    #1 $display("assigned: port %0d outside %0d", c.o, v);
  end
endmodule
