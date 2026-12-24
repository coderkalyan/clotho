// 20.11, 16.17: $assertpassoff and $assertpasson, assertion type 31, apply to expect statements.
module top;
  bit clk;
  bit v = 1;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin
    $assertpassoff;
    expect (@(posedge clk) v) $display("pass");
    #1 $display("first done");
    $assertpasson;
    expect (@(posedge clk) v) $display("pass");
    #1 $display("second done");
  end
endmodule
