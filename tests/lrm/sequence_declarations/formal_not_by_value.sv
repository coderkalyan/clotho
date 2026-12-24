// 16.8.1: arguments are not passed by value, so each reference samples the actual anew.
module top;
  bit clk;
  bit a;
  int n;
  bit [1:5] ta = 5'b11010;

  sequence falls(bit x);
    x ##1 !x;
  endsequence

  cover property (@(posedge clk) falls(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 5; n++) begin
      a = ta[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
