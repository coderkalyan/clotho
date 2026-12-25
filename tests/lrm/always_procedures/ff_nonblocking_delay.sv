// 9.2.2.4: the delay of a nonblocking assignment does not block, so always_ff
// may contain it.
module top;
  logic clk = 0;
  int d = 5;
  int q;

  always_ff @(posedge clk) q <= #2 d;

  initial begin
    #1 clk = 1;
    #1 $display("at %0d: q=%0d", $time, q);
    #2 $display("at %0d: q=%0d", $time, q);
  end
endmodule
