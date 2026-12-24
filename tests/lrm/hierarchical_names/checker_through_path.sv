// 23.6: a hierarchical reference into a checker is not permitted.
module top;
  logic a = 1;

  checker chk(logic s);
    bit seen = 1;
  endchecker

  chk c(a);

  initial begin
    #1;
    $display("%0d", top.c.seen);
  end
endmodule
