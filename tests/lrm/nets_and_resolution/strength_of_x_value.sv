// 28.11, 28.12.2: an unknown value stays x whatever the two strengths. With one of them highz
// it is H or L, which has levels in both parts, so its value is x too.
module top;
  wire (strong1, weak0) a = 1'bx;
  wire (weak1, pull0) b = 1'bx;
  wire (pull1, pull0) c = 1'bx;
  wire (strong1, highz0) h = 1'bx;
  wire (highz1, weak0) l = 1'bx;
  initial begin
    #1;
    $display("both parts %b %b %b", a, b, c);
    $display("highz0 %b", h);
    $display("highz1 %b", l);
  end
endmodule
