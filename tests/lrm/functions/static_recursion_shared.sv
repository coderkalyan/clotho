// 13.4.2: the activations of a static function share its items, so the innermost
// call leaves its argument in the n of the outer ones.
module top;
  function int f(int n);
    if (n > 0) void'(f(n - 1));
    return n;
  endfunction

  initial $display("%0d", f(3));
endmodule
