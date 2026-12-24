// A repeat event control waits for the third edge with the value taken at the start.
module t;
  bit clk = 0;
  int a = 1, b = 2;
  initial begin
    a = repeat (3) @(posedge clk) b;
    $display("next t=%0d a=%0d", $time, a);
  end
  initial #3 b = 3;
  // Rising edges at 2, 6, 10 and 14.
  initial repeat (8) #2 clk = ~clk;
endmodule
