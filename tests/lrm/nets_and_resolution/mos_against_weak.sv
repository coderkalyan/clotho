// 28.13, 28.12.1: an nmos passes the strong strength of its data, which beats a weak driver
// of the other value. When it is off its output is z, and the weak driver determines the net.
module top;
  logic en;
  wire one = 1'b1;
  wire zero = 1'b0;
  wire a, b;
  nmos n1 (a, one, en);
  nmos n2 (b, zero, en);
  assign (weak1, weak0) a = 1'b0;
  assign (weak1, weak0) b = 1'b1;
  initial begin
    en = 1'b1;
    #1 $display("on %b %b", a, b);
    en = 1'b0;
    #1 $display("off %b %b", a, b);
  end
endmodule
