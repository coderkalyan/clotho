// 7.9.10, 13.5.2: entries added through a ref argument appear in the caller's
// array at once.
module top;
  int a[int];
  function automatic void change(ref int x[int]);
    x[2] = 22;
    $display("during num %0d value %0d", a.num(), a[2]);
    x.delete(1);
  endfunction
  initial begin
    a[1] = 10;
    change(a);
    $display("after num %0d exists %0d", a.num(), a.exists(1));
  end
endmodule
