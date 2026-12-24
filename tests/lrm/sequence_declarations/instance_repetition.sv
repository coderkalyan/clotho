// 16.8, 16.9.2: a repetition of an instance repeats the whole sequence.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b101010;
  bit [1:6] tb = 6'b010100;

  sequence s;
    a ##1 b;
  endsequence

  cover property (@(posedge clk) s[*2]) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
