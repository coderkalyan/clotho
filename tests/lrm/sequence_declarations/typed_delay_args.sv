// 16.8.1: formals of type shortint may give a delay and a repetition count.
module top;
  parameter my_delay = 2;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b100000;
  bit [1:6] tb = 6'b001110;
  bit [1:6] tc = 6'b000011;

  // a ##2 b[*3:$] ##1 c
  sequence s(max, shortint delay1, delay2, min);
    a ##delay1 b[*min:max] ##delay2 c;
  endsequence

  cover property (@(posedge clk) s($, my_delay, my_delay-1, 3)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
