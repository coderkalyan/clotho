// Table 23-1: an internal wand or wor dominates an external wire, so the drivers
// inside the module are resolved by the port's type.
module child(output wand a, output wor o);
  assign a = 1'b0;
  assign a = 1'b1;
  assign o = 1'b0;
  assign o = 1'b1;
endmodule

module top;
  wire a, o;
  child c(a, o);

  initial begin
    #1 $display("wand %b", a);
    $display("wor %b", o);
  end
endmodule
