// 16.14.4: a restrict statement is not verified in simulation; violating it is not an error.
module top;
  bit clk, a;

  restrict property (@(posedge clk) a);

  initial begin
    #5 clk = 1;
    #5 $display("done");
  end
endmodule
