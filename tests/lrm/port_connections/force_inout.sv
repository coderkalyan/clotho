// 10.6.2, 23.3.3: a force on the net on one side of an inout port overrides that
// net's drivers and reaches the other side, in both directions. The other side
// has no driver, so the result is the same whether or not the nets are merged.
module passive(inout wire p);
endmodule

module driving(inout wire p);
  assign p = 1'b0;
endmodule

module top;
  wire a, b;
  assign a = 1'b0;
  passive c(a);
  driving d(b);

  initial begin
    #1 force a = 1'b1;
    force d.p = 1'b1;
    #1 $display("forced outside: outside %b inside %b", a, c.p);
    $display("forced inside: outside %b inside %b", b, d.p);
    release a;
    release d.p;
    #1 $display("released outside: outside %b inside %b", a, c.p);
    $display("released inside: outside %b inside %b", b, d.p);
  end
endmodule
