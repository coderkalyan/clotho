// Table 23-1: through an inout port a tri1 or tri0 on either side pulls the wire
// on the other, with pull strength (28.15.1).
module pull_inside(inout tri1 p);
endmodule

module pull_outside(inout wire p);
endmodule

module top;
  wire a;
  tri0 b;
  pull_inside i(a);
  pull_outside o(b);

  initial begin
    #1 $display("tri1 inside %v %v", a, i.p);
    $display("tri0 outside %v %v", b, o.p);
  end
endmodule
