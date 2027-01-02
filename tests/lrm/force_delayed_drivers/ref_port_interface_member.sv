// A force through a ref port (23.3.3.2) holds the interface member the port is
// connected to and no other (10.6.2): the delayed assignment to the same member
// of another instance updates it.
interface intf;
  logic [7:0] v;
endinterface

module forcer(ref logic [7:0] r);
  initial #1 force r = 9;
endmodule

module top;
  intf a(), b();
  logic [7:0] i = 1;

  assign #2 a.v = i;
  assign #2 b.v = i;
  forcer f(a.v);

  initial #5 $display("%0d %0d", a.v, b.v);
endmodule
