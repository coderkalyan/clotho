// 6.21, 26.2: the package's own lifetime, not the caller's, is the default of its functions.
package automatic autos;
  int calls;
  function int count();
    int n;
    n++;
    calls++;
    return n;
  endfunction
endpackage

package plain;
  function int count();
    int n;
    n++;
    return n;
  endfunction
endpackage

module other;
  initial begin
    void'(plain::count());
    void'(autos::count());
  end
endmodule

module automatic top;
  int r;
  other u();
  initial begin
    #1;
    r = plain::count();
    $display("static function %0d", r);
    r = autos::count();
    $display("automatic function %0d", r);
    $display("package variable %0d", autos::calls);
  end
endmodule
