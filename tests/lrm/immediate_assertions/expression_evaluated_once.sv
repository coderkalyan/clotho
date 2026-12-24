// 16.3: the expression is evaluated when the statement is executed, once, with or without actions.
module top;
  int n;
  function automatic int bump(int r);
    n++;
    return r;
  endfunction
  initial begin
    n = 0;
    assert (bump(1));
    $display("assert without actions: %0d", n);
    n = 0;
    assert (bump(0)) $display("pass"); else $display("fail");
    $display("assert with actions: %0d", n);
    n = 0;
    assume (bump(1));
    $display("assume without actions: %0d", n);
  end
endmodule
