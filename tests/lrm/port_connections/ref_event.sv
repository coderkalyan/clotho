// 23.3.3.2, 15.5: a ref port of type event is the event connected to it in that
// instance. A trigger outside wakes a process waiting on the port, and a trigger
// through a port wakes those waiting outside or on another port.
module count(ref event e, output int n);
  always @(e) n = n + 1;
endmodule

module pulse(ref event e, input go);
  always @(posedge go) -> e;
endmodule

module top;
  event x0, x1;
  int n0, n1;
  int outside = 0;
  logic go = 1'b0;
  count c0(x0, n0);
  count c1(x1, n1);
  pulse p(x1, go);
  always @(x1) outside = outside + 1;

  initial begin
    #1 -> x0;
    #1 -> x0;
    -> x1;
    #1 $display("triggered outside: ports %0d %0d outside %0d", n0, n1, outside);
    go = 1'b1;
    #1 $display("triggered inside: ports %0d %0d outside %0d", n0, n1, outside);
  end
endmodule
