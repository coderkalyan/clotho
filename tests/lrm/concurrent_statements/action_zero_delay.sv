// 4.4.2.7, 4.5: #0 in an action block resumes from the Re-Inactive region,
// before the design process that the action wakes runs in the Active region.
module top;
  bit clk, a, flag;

  assert property (@(posedge clk) a) begin
    flag = 1;
    #0 $display("%0d action resumes", $time);
  end else $display("fail");

  always @(flag) $display("%0d design wakes", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
