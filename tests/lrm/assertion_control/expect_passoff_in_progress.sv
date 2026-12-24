// 20.11, 16.17: an expect statement counts as executing as soon as it is reached, so PassOff before its
// first clock tick does not affect it.
module top;
  bit clk;
  bit a = 1, b = 1;

  initial repeat (4) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial #2 $assertpassoff;

  initial begin
    expect (@(posedge clk) a ##1 b) $display("reached before: pass");
    #1;
    expect (@(posedge clk) a ##1 b) $display("reached after: pass");
    #1 $display("done");
  end
endmodule
