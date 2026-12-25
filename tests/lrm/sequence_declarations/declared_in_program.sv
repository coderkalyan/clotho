// 16.8: a named sequence may be declared in a program.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  // Has no initial procedure, so it does not end the simulation.
  program watch;
    sequence s;
      a ##1 b;
    endsequence

    cover property (@(posedge clk) s) $display("match at tick %0d", n);
  endprogram

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
