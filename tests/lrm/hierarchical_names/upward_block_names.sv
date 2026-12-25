// 23.8: an upward path can start with a generate block or a subroutine of an ancestor.
module child;
  initial begin
    #1;
    $display("loop generate block %0d", g[0].v);
    $display("enclosing generate block %0d", h.w);
    $display("task %0d", t.x);
  end
endmodule

module top;
  for (genvar i = 0; i < 2; i++) begin : g
    int v = i + 5;
    if (i == 1) begin : h
      int w = 8;
      child c();
    end
  end

  task t;
    int x;
    x = 9;
  endtask

  initial t();
endmodule
