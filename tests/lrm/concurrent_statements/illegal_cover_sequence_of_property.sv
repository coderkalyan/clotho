// 16.14.3: cover sequence takes a sequence_expr, not a property such as an implication.
module top;
  bit clk, a, b, c, d;
  int q;

  always @(posedge clk) q <= q + 1;

  task tick(bit va, bit vb, bit vc, bit vd);
    a = va; b = vb; c = vc; d = vd;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover sequence (@(posedge clk) (a ##[1:3] b) |-> (c ##2 d))
    $display("%0d matched q=%0d", $time, q);

  initial begin
    tick(1, 0, 1, 0);
    tick(0, 1, 0, 0);
    tick(0, 1, 0, 1);
    tick(0, 1, 0, 0);
  end
endmodule
