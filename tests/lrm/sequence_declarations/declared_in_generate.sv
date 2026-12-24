// 16.8: a named sequence may be declared in a generate block, once per instance of it.
module top;
  bit clk;
  bit a;
  int v;
  int n;

  for (genvar i = 0; i < 2; i++) begin : g
    sequence s;
      a ##1 v == i;
    endsequence

    cover property (@(posedge clk) s) $display("block %0d: match at tick %0d", i, n);
  end

  initial
    for (n = 1; n <= 4; n++) begin
      a = (n == 1 || n == 3);
      v = (n == 2) ? 1 : 0;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
