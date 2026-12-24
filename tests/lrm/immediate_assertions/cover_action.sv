// 16.3: the pass statement of a cover runs every time the expression is true; a false one does nothing.
module top;
  logic u = 1'bx;
  initial begin
    for (int i = 0; i < 5; i++)
      cover (i % 2 == 1) $display("hit %0d", i);
    cover (u) $display("hit x");
    $display("done");
  end
endmodule
