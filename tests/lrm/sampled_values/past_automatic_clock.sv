// The clocking event of $past shall not use an automatic variable.
module top;
  bit clk, show;
  logic [1:0] b;

  always @(posedge clk)
    if (show)
      for (int i = 0; i < 2; i++)
        $display("b[%0d]: past=%b", i, $past(b[i],,, @(posedge b[i])));

  initial begin
    b = 2'b10;
    #5 clk = 1;
    #5 clk = 0;
    show = 1;
    b = 2'b01;
    #5 clk = 1;
    #5;
  end
endmodule
