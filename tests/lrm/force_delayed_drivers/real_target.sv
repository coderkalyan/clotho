// A real variable keeps its fraction when forced and when the delayed
// assignment is reestablished.
module top;
  real x, r;
  assign #5 r = x;
  initial begin
    x = 1.5;
    #10 force r = 2.25;
    #10 x = 3.75;
    #10 $display("forced r=%0.2f", r);
    release r;
    #10 $display("released r=%0.2f", r);
    $finish;
  end
endmodule
