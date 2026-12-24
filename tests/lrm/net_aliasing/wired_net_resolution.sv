// Drivers on two names resolve together, by the net type the names share.
module top;
  wire v, w;
  wand a, b;
  wor o, p;
  assign v = 1'b1;
  assign w = 1'b0;
  assign a = 1'b1;
  assign b = 1'b0;
  assign o = 1'b1;
  assign p = 1'b0;
  alias v = w;
  alias a = b;
  alias o = p;

  initial begin
    #1 $display("wire: %b %b", v, w);
    $display("wand: %b %b", a, b);
    $display("wor: %b %b", o, p);
    $finish;
  end
endmodule
