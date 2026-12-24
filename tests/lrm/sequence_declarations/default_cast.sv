// 16.8.1: a default actual argument is cast to the type of its formal argument.
module top;
  bit clk;
  bit [1:0] v;
  int n;

  sequence s(bit x = v);
    x;
  endsequence

  cover property (@(posedge clk) s) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      v = (n == 1) ? 2'b10 : (n == 2) ? 2'b01 : 2'b11;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
