// Table 16-3, 16.12.7: nexttime binds tighter than |->, so this is
// (nexttime a) |-> b, whose antecedent is not a sequence.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) nexttime a |-> b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
