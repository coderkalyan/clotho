// Table 16-3, 16.12.7: until binds tighter than |->, so this is
// (a until b) |-> c, whose antecedent is not a sequence.
module top;
  bit clk, a, b, c;
  assert property (@(posedge clk) a until b |-> c);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
