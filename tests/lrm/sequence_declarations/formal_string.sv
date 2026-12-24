// 16.8: a formal argument may have any type allowed for an operand, such as string.
module top;
  bit clk;
  string v;
  int n;

  sequence s(string x);
    x == "go";
  endsequence

  cover property (@(posedge clk) s(v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      if (n == 2) v = "go";
      else v = "stop";
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
