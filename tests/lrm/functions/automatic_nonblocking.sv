// 6.21: an automatic variable shall not be written with a nonblocking assignment.
module top;
  function automatic void f(int v);
    int n;
    n <= v;
  endfunction

  initial $display("done");
endmodule
