// 20.11, 16.17: $assertfailoff stops the fail action of expect statements, including the default
// $error, until $assertfailon.
module top;
  bit clk, v;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin
    $assertfailoff;
    expect (@(posedge clk) v);
    #1 $display("first done");
    $assertfailon;
    expect (@(posedge clk) v) else $display("fail");
    #1 $display("second done");
  end
endmodule
