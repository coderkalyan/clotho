// 16.14: a concurrent assertion can be placed in a program.
program checks(input logic clk, input logic a);
  assert property (@(posedge clk) a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);
endprogram

module top;
  bit clk, a;

  checks p(clk, a);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0; a = 0;
    #5 clk = 1;
  end
endmodule
