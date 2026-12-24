// 16.8: in the body, a formal argument hides a variable of the same name.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b000010;
  bit [1:6] tc = 6'b011001;

  sequence s(b);
    a ##1 b;
  endsequence

  cover property (@(posedge clk) s(c)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
