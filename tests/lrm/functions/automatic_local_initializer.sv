// 6.21: an initializer in an automatic function needs no lifetime keyword and is
// evaluated on each call.
module top;
  function automatic int f(int a);
    int n = a * 2;
    n++;
    return n;
  endfunction

  initial begin
    $display("%0d", f(5));
    $display("%0d", f(7));
  end
endmodule
