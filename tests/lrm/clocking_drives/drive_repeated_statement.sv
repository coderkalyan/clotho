// 14.16, 14.16.2: one drive statement executed again while its earlier drives are
// pending. Each of them is made at its own time: a waits for a cycle delay, b for
// a skew longer than the clock period.
module t;
  bit clk;
  int a, b;
  clocking cb @(posedge clk);
    output a;
    output #12 b;
  endclocking
  initial repeat (10) #5 clk = !clk;
  always @(a) $display("%0d a=%0d", $time, a);
  always @(b) $display("%0d b=%0d", $time, b);
  initial begin
    @(cb);
    for (int i = 1; i <= 3; i++) begin
      cb.a <= ##2 i;
      cb.b <= i;
      @(cb);
    end
  end
endmodule
