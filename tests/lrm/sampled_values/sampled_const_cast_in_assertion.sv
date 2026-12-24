// In a module-level assertion a const cast is read once, when the attempt starts, and
// keeps that value for the attempt. It is the current value then, not the sampled one.
module top;
  bit clk, go;
  int x;

  cover property (@(posedge clk) go ##1 (const'(x) == 1))
    $display("holds");

  initial begin
    go = 1;
    #10 x = 1; clk = 1;       // 10: sampled x=0, current x=1
    #5 clk = 0; go = 0; x = 3;
    #5 x = 2; clk = 1;        // 20: sampled x=3, current x=2
    #5;
  end
endmodule
