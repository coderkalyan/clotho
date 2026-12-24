// 20.11: Off does not affect expect statements, even when every type is selected.
module top;
  bit clk;
  bit v = 1;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin
    $assertcontrol(4);
    expect (@(posedge clk) v) $display("first pass"); else $display("first fail");
    #1 v = 0;
    expect (@(posedge clk) v) $display("second pass"); else $display("second fail");
  end
endmodule
