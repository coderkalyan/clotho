// 16.5.1: $past of an expression with an automatic variable takes the past of the static part
// and the saved value of the automatic one.
module t;
  bit clk, second;
  bit [1:0] a = 2'b01;
  always @(posedge clk)
    if (second)
      for (int i = 0; i < 2; i++)
        assert property ($past(a[i]) == (i == 0)) $display("past of own bit");
        else $display("wrong value");
  initial begin
    #10 clk = 1;
    #5 clk = 0; second = 1; a = 2'b10;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
