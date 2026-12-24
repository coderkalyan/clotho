// 16.14: a concurrent assertion can be placed in an interface.
interface bus(input logic clk);
  bit a;

  assert property (@(posedge clk) a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);
endinterface

module top;
  bit clk;

  bus b(clk);

  initial begin
    b.a = 1;
    #5 clk = 1;
    #5 clk = 0; b.a = 0;
    #5 clk = 1;
  end
endmodule
