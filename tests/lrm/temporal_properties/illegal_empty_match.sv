// 16.12.22 a: a sequence used as a property does not admit an empty match, even
// beside nonempty ones.
module top;
  bit clk, a;
  assert property (@(posedge clk) a[*0:2]);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
