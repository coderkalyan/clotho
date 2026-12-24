// 16.8.1: a formal of type bit turns x and z in its actual into 0.
module top;
  bit clk;
  logic v;
  int n;
  logic [1:4] tv = 4'bx10z;

  sequence s(bit x);
    !x;
  endsequence

  cover property (@(posedge clk) s(v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      v = tv[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
