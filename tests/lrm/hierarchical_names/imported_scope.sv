// 23.7 c: a path that starts with an imported function is resolved in its package.
package p;
  function void f(input int n);
    int x;
    x = n;
  endfunction
endpackage

module child;
  import p::*;
  initial begin
    #1;
    p::f(5);
    $display("imported %0d", f.x);
    $display("prefixed %0d", p::f.x);
  end
endmodule

module top;
  function void f(input int n);
    int x;
    x = n;
  endfunction

  child c();
  initial f(9);
endmodule
