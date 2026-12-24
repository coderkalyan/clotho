// 13.4.2: the items of an automatic function cannot be accessed hierarchically.
module top;
  function automatic void f();
    int n;
    n++;
  endfunction

  initial $display("%0d", f.n);
endmodule
