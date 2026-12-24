// In an unclocked named sequence the clock is that of each instance.
module top;
  bit a, b, v;

  sequence rise;
    $rose(v);
  endsequence

  cover property (@(posedge a) rise) $display("a: rise at %0d", $time);
  cover property (@(posedge b) rise) $display("b: rise at %0d", $time);

  initial begin
    #10 a = 1;                // 10: v=0
    #5 v = 1;
    #5 b = 1; a = 0;          // 20: v=1
    #10 a = 1; b = 0;         // 30: v=1
    #10 b = 1; a = 0;         // 40: v=1
    #5 v = 0;
    #5 a = 1; b = 0;          // 50: v=0
    #5 v = 1;
    #5 b = 1;                 // 60: v=1
    #5;
  end
endmodule
