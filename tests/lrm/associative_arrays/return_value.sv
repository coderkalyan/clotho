// 7.9.9: an associative array returned by a function can be assigned.
module top;
  typedef int aa_t[int];
  aa_t a;
  function automatic aa_t squares(int n);
    aa_t r;
    for (int i = 1; i <= n; i++) r[i] = i * i;
    return r;
  endfunction
  initial begin
    a[100] = 1;
    a = squares(3);
    $display("num %0d value %0d", a.num(), a[3]);
  end
endmodule
