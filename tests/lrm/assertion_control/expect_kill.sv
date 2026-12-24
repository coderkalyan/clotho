// 20.11: Kill does not affect an expect statement that is waiting for its property.
module top;
  bit clk;
  bit a = 1, b = 1;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial #12 $assertcontrol(5);

  initial begin
    expect (@(posedge clk) a ##1 b) $display("pass"); else $display("fail");
    #1 $display("done");
  end
endmodule
