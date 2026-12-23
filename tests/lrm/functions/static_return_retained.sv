// 13.4.2: the implicit variable of a static function is static as well, so a
// call that does not assign it returns the value of the call before.
module top;
  function int f(bit set, int v);
    if (set) f = v;
  endfunction

  initial begin
    $display("%0d", f(1'b1, 7));
    $display("%0d", f(1'b0, 9));
  end
endmodule
