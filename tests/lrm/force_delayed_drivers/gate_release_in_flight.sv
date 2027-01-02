// A delayed gate has an output change in flight at the release. The variable
// returns to the present gate output, and the change arrives at its own time.
module top;
  logic a, y;
  buf #5 g(y, a);
  always @(y) $display("%0d y=%b", $time, y);
  initial begin
    a = 0;
    #10 force y = 1;
    #10 a = 1;
    #2  release y;
    #10 $finish;
  end
endmodule
