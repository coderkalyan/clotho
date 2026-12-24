// 16.8: a formal argument may have an unpacked dimension.
module top;
  bit clk;
  bit v [2];
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  sequence s(bit x [2]);
    x[0] ##1 x[1];
  endsequence

  cover property (@(posedge clk) s(v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      v[0] = ta[n];
      v[1] = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
