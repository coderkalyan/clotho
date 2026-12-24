// 23.3.3.2, 6.5: an output variable is a driver of the net outside, not the same
// object. It keeps its own value whatever the net resolves to or is forced to.
module child(input var logic d, output logic o);
  assign o = d;
endmodule

module top;
  logic c = 1'b0, d = 1'b1;
  wire w;
  assign w = c;
  child s(d, w);

  wand a;
  child high(1'b1, a);
  child low(1'b0, a);

  initial begin
    #1 $display("conflict: net %b port %b", w, s.o);
    c = 1'b1;
    d = 1'bz;
    #1 $display("port off: net %b port %b", w, s.o);
    force w = 1'b0;
    #1 $display("net forced: net %b port %b", w, s.o);
    $display("wand: net %b ports %b %b", a, high.o, low.o);
  end
endmodule
