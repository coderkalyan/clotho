// A force on a variable overrides the delayed gate that drives it, both for an
// output change in flight and for input changes during the force.
module top;
  logic a, y;
  buf #5 g(y, a);
  always @(y) $display("%0d change y=%b", $time, y);
  initial begin
    a = 0;
    #10 a = 1;
    #2  force y = 0;
    #8  a = 0;
    #10 a = 1;
    #10 $display("%0d y=%b", $time, y);
    $finish;
  end
endmodule
