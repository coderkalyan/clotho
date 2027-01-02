// A delayed gate output changes during the force. The release shows the new
// output in the same time step, with no further gate delay.
module top;
  logic a, y;
  buf #5 g(y, a);
  always @(y) $display("%0d y=%b", $time, y);
  initial begin
    a = 0;
    #10 force y = 0;
    #10 a = 1;
    #20 release y;
    #10 $finish;
  end
endmodule
