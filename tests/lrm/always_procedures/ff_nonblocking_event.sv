// 9.2.2.4: the event control within a nonblocking assignment is a second event
// control, though it does not block. The clause leaves this open; it is a ruling.
module top;
  logic clk, e;
  int a, y;
  always_ff @(posedge clk) y <= @(e) a;
endmodule
