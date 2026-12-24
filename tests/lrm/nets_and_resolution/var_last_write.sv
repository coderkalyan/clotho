// 6.5: several procedures may write one variable, and the last write determines its value.
module top;
  logic v = 1'b0;
  initial #2 v = 1'b1;
  initial #4 v = 1'b0;
  initial begin
    #1 $display("%b", v);
    #2 $display("%b", v);
    #2 $display("%b", v);
  end
endmodule
