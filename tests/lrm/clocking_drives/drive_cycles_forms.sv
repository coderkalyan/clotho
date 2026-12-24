// 14.16, Syntax 14-5: the cycle delay of a drive may be an identifier or a
// parenthesized expression.
module t;
  bit clk, a, b;
  int n = 1;
  clocking cb @(posedge clk);
    output a, b;
  endclocking
  initial repeat (8) #5 clk = !clk;
  always @(a) $display("%0d a=%b", $time, a);
  always @(b) $display("%0d b=%b", $time, b);
  initial begin
    @(cb);
    cb.a <= ##n 1;
    cb.b <= ##(n + 1) 1;
  end
endmodule
