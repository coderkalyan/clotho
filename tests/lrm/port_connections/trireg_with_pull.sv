// Table 23-1: tri0 and tri1 dominate trireg on either side of a port, so a
// released net returns to the pulled value instead of holding its charge.
module pull_inside(inout tri0 p);
endmodule

module charge_inside(inout trireg p);
endmodule

module top;
  logic en = 1'b1;
  trireg a;
  tri1 b;
  assign a = en ? 1'b1 : 1'bz;
  assign b = en ? 1'b0 : 1'bz;
  pull_inside i(a);
  charge_inside o(b);

  initial begin
    #1 $display("driven %v %v, %v %v", a, i.p, b, o.p);
    en = 1'b0;
    #1 $display("released %v %v, %v %v", a, i.p, b, o.p);
  end
endmodule
