// 6.21, 13.4.4: a static variable of a function may be written with a nonblocking
// assignment, which takes effect after the function has returned.
module top;
  function void f(int v);
    static int n;
    n <= v;
  endfunction

  initial begin
    f(5);
    $display("%0d", f.n);
    #1 $display("%0d", f.n);
  end
endmodule
