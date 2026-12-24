// 16.7, 16.8: named arguments may follow positional ones in the same list.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b100100;
  bit [1:6] tb = 6'b010010;
  bit [1:6] tc = 6'b001000;

  sequence s(x, y, z);
    x ##1 y ##1 z;
  endsequence

  cover property (@(posedge clk) s(a, .z(c), .y(b))) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
