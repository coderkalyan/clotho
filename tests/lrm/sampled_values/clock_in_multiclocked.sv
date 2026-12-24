// In a multiclocked sequence the clock is the one that flows to the function.
module top;
  bit a, b, v;
  bit go = 1;

  cover property (@(posedge a) go ##1 @(posedge b) $rose(v))
    $display("rose at %0d", $time);

  initial begin
    #5 b = 1;                 // 5: v=0
    #2 b = 0; v = 1;
    #3 a = 1;                 // 10: v=1
    #10 b = 1;                // 20: v=1
    #5;
  end
endmodule
