// 7.9.10: passing an associative array by value gives the subroutine a local copy.
module top;
  int a[int];
  function automatic void change(int x[int]);
    x[1] = 11;
    x[2] = 22;
    $display("inside num %0d value %0d", x.num(), x[1]);
  endfunction
  initial begin
    a[1] = 10;
    change(a);
    $display("outside num %0d value %0d", a.num(), a[1]);
  end
endmodule
