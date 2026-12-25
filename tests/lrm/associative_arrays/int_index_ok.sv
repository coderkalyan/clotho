// 7.8.4: legal counterpart of int_index_real: the cast is explicit.
module top;
  int a[int];
  real r;
  initial begin
    r = 2.6;
    a[int'(r)] = 1;
    $display("num %0d exists %0d", a.num(), a.exists(3));
  end
endmodule
