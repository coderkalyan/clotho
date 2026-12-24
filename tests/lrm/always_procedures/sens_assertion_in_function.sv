// 9.2.2.2.1: the expression of an immediate assertion in a called function is in
// the list.
module top;
  int e;

  function void check();
    assert (e < 100);
  endfunction

  always_comb begin
    check();
    if ($time > 0) $display("run at %0d", $time);
  end

  initial #1 e = 1;
endmodule
