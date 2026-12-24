// 16.8: an instance has every match of its body, not only the first.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:4] ta = 4'b1000;
  bit [1:4] tb = 4'b0110;
  bit [1:4] tc = 4'b0001;

  sequence s;
    a ##[1:2] b;
  endsequence

  cover property (@(posedge clk) s ##1 c) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
