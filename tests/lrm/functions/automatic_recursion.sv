// 13.4.2: each call of an automatic function has its own formal, local variable
// and implicit variable, also when it is reentered through another function.
module top;
  function automatic int f(int n);
    int l;
    l = n * 10;
    f = n * 100;
    if (n > 0) g(n - 1);
    return f + l + n;
  endfunction : f

  function automatic void g(int n);
    void'(f(n));
  endfunction

  initial $display("%0d", f(3));
endmodule
