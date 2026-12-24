// 16.14.1: an action block shall not include a concurrent assert, not even inside a block.
module top;
  bit clk, a, b;

  assert property (@(posedge clk) a) begin
    assert property (@(posedge clk) b) $display("%0d b", $time); else $display("%0d not b", $time);
  end else $display("%0d fail", $time);

  initial begin
    a = 1; b = 1;
    #5 clk = 1;
    #5 clk = 0; b = 0;
    #5 clk = 1;
  end
endmodule
