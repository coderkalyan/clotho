// 7.9.9, 13.5: the copy-out of an output argument replaces the actual's entries.
module top;
  int a[int];
  function automatic void fill(output int x[int]);
    x[1] = 11;
  endfunction
  initial begin
    a[9] = 99;
    fill(a);
    $display("num %0d exists %0d value %0d", a.num(), a.exists(9), a[1]);
  end
endmodule
