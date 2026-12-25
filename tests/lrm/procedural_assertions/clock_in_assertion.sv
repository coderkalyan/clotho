// 16.14.6 (c) 2: the clock may appear within assertion statements and still be inferred: in the
// property, in the action block and in an immediate assertion.
module t;
  bit clk, dclk;
  default clocking @(posedge dclk); endclocking
  always @(posedge clk) begin
    assert (clk) else $display("immediate");
    assert property (!clk) $display("attempt at %0d clk %b", $time, clk);
    else $display("fail at %0d", $time);
  end
  initial begin
    #10 clk = 1;
    #10 dclk = 1;
    #10 $finish;
  end
endmodule
