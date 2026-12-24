// 9.4.2.3 with 4.5: the iff expression is evaluated when clk changes, before a
// nonblocking assignment made at the same edge takes effect.
module top;
  logic clk = 0, en = 1;

  always @(posedge clk) en <= 0;
  always @(posedge clk iff en) $display("event at %0d", $time);

  initial begin
    #1 clk = 1;  // en is 1 until the nonblocking update
    #1 clk = 0;
    #1 clk = 1;  // en is 0
  end
endmodule
