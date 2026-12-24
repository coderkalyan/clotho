// 13.4.2: formals have the lifetime of the function: an output that is not
// assigned returns its old value if static, its default value if automatic.
module top;
  int x;

  function void keep(bit w, output int o);
    if (w) o = 5;
  endfunction

  function automatic void fresh(bit w, output int o);
    if (w) o = 5;
  endfunction

  initial begin
    keep(1'b1, x);
    x = 99;
    keep(1'b0, x);
    $display("static %0d", x);
    fresh(1'b1, x);
    x = 99;
    fresh(1'b0, x);
    $display("automatic %0d", x);
  end
endmodule
