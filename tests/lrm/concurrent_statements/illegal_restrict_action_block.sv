// 16.14.4: a restrict statement has no action block.
module top;
  bit clk, a;

  restrict property (@(posedge clk) a) $display("pass");

  initial begin
    #5 clk = 1;
    #5 $display("done");
  end
endmodule
