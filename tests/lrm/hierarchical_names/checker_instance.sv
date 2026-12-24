// 23.6: a module with a checker instance, and a path that stays out of it.
module top;
  logic a = 1;

  checker chk(logic s);
    bit seen = 1;
  endchecker

  chk c(a);

  initial begin
    #1;
    $display("%0d", top.a);
  end
endmodule
