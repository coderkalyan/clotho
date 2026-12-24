// 28.11, 28.12.1: a driver whose value has the strength highz leaves the net to the other
// driver, and the net is z when both do so. Each line: the two drivers, by the strength that
// matters and the value.
module top;
  logic d;
  wire a, b, c;
  assign (highz1, strong0) a = d;
  assign (weak1, weak0) a = 1'b1;
  assign (strong1, highz0) b = d;
  assign (strong1, highz0) b = 1'b0;
  assign (highz1, strong0) c = d;
  assign (strong1, highz0) c = 1'b0;
  initial begin
    d = 1'b1;
    #1;
    $display("highz1 1, weak 1: %b", a);
    $display("highz0 1, highz0 0: %b", b);
    $display("highz1 1, highz0 0: %b", c);
    d = 1'b0;
    #1;
    $display("highz1 0, weak 1: %b", a);
    $display("highz0 0, highz0 0: %b", b);
    $display("highz1 0, highz0 0: %b", c);
  end
endmodule
