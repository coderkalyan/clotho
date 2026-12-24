// 13.4.2: a function defined in an automatic module or package is automatic.
package automatic p;
  function int f(int n);
    if (n > 0) void'(f(n - 1));
    return n;
  endfunction
endpackage

module automatic top;
  function int f(int n);
    if (n > 0) void'(f(n - 1));
    return n;
  endfunction

  initial begin
    $display("module %0d", f(3));
    $display("package %0d", p::f(3));
  end
endmodule
