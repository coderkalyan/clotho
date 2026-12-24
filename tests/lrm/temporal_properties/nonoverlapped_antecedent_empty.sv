// 16.12.22 c: the antecedent of |=> may admit only empty matches. The consequent
// is then checked at the starting tick itself (16.12.7).
module top;
  bit clk, a, b;
  bit [0:3] b_trace = 4'b0110;
  int fail;

  assert property (@(posedge clk) a[*0] |=> b) else fail++;

  initial begin
    for (int i = 0; i < 4; i++) begin
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      $display("tick %0d: b=%b fail=%0d", i, b, fail);
    end
    $finish;
  end
endmodule
