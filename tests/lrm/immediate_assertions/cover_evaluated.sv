// 16.3: an immediate cover evaluates its expression each time it executes, even without a pass
// statement; when false it does nothing, for only assert and assume call $error by default.
module top;
  int n;
  function automatic int bump(int r);
    n++;
    return r;
  endfunction
  initial begin
    n = 0;
    for (int i = 0; i < 3; i++) cover (bump(i % 2));
    $display("evaluated %0d times", n);
  end
endmodule
