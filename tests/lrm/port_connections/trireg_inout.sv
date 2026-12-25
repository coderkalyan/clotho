// 23.3.3.7: a trireg dominates the wire joined to it, inside or outside: once
// the drivers turn off, both sides hold the value at the trireg's own strength.
module charge_inside(p);
  inout p;
  trireg (large) p;
endmodule

module charge_outside(inout wire p);
endmodule

module top;
  logic en = 1'b1;
  wire a;
  trireg (small) b;
  assign a = en ? 1'b1 : 1'bz;
  assign b = en ? 1'b0 : 1'bz;
  charge_inside i(a);
  charge_outside o(b);

  initial begin
    #1 $display("driven %v %v, %v %v", a, i.p, b, o.p);
    en = 1'b0;
    #1 $display("held %v %v, %v %v", a, i.p, b, o.p);
  end
endmodule
