// 6.6.5, 28.15.1: tri0 always has a pull 0 and tri1 a pull 1: it is the value of an undriven
// net, beats a weak driver and conflicts with a pull one.
module top;
  tri0 a, c, e;
  tri1 b, d, f;
  assign (weak1, weak0) c = 1'b1;
  assign (weak1, weak0) d = 1'b0;
  assign (pull1, pull0) e = 1'b1;
  assign (pull1, pull0) f = 1'b0;
  initial begin
    #1;
    $display("undriven %v %v", a, b);
    $display("weak %v %v", c, d);
    $display("pull %v %v", e, f);
  end
endmodule
