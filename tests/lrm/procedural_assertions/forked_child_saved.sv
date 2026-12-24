// 16.14.6, 16.14.6.1, 9.3.2: an assertion in a forked child has the clock inferred for the procedure
// and saves the variable of its own fork block, though the child ends before the instance matures.
module t;
  bit clk, dclk;
  bit [3:0] hit;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk)
    for (int i = 0; i < 3; i++)
      fork
        automatic int j = i;
        assert property (j < 3) hit[j] = 1; else $display("fail");
      join_none
  initial begin
    #10 clk = 1;
    #5 $display("%b", hit);
    $finish;
  end
endmodule
