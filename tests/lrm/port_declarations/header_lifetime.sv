// The lifetime in a module header may be static: the module's subroutines then keep
// their variables from call to call.
module static static_m;
  function int next();
    int n;
    n++;
    return n;
  endfunction
endmodule

module top;
  int r;
  static_m s();
  initial begin
    r = s.next();
    $display("first %0d", r);
    r = s.next();
    $display("second %0d", r);
  end
endmodule
