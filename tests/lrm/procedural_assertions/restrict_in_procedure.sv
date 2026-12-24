// 16.14.6: a restrict is also legal in a procedure; simulation does not verify it.
module t;
  bit clk;
  bit bad;
  always @(posedge clk)
    restrict property (bad);
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
