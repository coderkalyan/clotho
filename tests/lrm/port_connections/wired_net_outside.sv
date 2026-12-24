// Table 23-1: an external wand or wor dominates internal wires, so it resolves
// the output ports that drive it by its own type. It does so as well if the nets
// are not merged; only the external nets are read.
module child(input i, output wire o);
  assign o = i;
endmodule

module top;
  wand a;
  wor o;
  child a0(1'b0, a), a1(1'b1, a);
  child o0(1'b0, o), o1(1'b1, o);

  initial begin
    #1 $display("wand %b", a);
    $display("wor %b", o);
  end
endmodule
