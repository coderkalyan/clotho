// 13.4, 13.4.1: return supplies the result without writing the implicit variable,
// so the last call finds there what the first one assigned.
module top;
  function int f(int mode);
    if (mode == 1) f = 5;
    if (mode == 2) return 100;
  endfunction

  initial begin
    $display("%0d", f(1));
    $display("%0d", f(2));
    $display("%0d", f(0));
  end
endmodule
