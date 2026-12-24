// 16.8.1: the keyword untyped ends the reach of a preceding type.
module top;
  bit clk;
  bit a;
  bit [1:0] v;
  int n;

  sequence s(bit x, untyped y);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(a, v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = (n == 1 || n == 3);
      v = (n == 2) ? 2'b10 : (n == 4) ? 2'b01 : 2'b00;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
