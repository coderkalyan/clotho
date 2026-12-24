// 16.6, 11.4.7: the negation of x or z is x, so both the operand and its negation are false.
module top;
  bit clk;
  logic a;
  int n;
  logic [1:4] ta = 4'bxz01;
  bit [1:4] plain_fail, negated_fail;

  assert property (@(posedge clk) a) else plain_fail[n] = 1;
  assert property (@(posedge clk) !a) else negated_fail[n] = 1;

  initial begin
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("a fails:  %b", plain_fail);
    $display("!a fails: %b", negated_fail);
  end
endmodule
