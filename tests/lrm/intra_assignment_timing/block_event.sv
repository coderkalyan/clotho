// An event control evaluates the right-hand side first, then waits for the edge.
module t;
  bit clk = 0;
  int a = 1, b = 2;
  initial begin
    a = @(posedge clk) b;
    $display("next t=%0d a=%0d", $time, a);
  end
  initial begin
    #2 b = 3;
    #1 $display("t=3 a=%0d", a);
    #1 clk = 1;
  end
endmodule
