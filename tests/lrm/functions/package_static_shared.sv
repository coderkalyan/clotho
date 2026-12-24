// 13.4.2, 6.21: the static variables of a package or $unit function exist once,
// whichever instance calls the function.
package p;
  function int count();
    int n;
    n++;
    return n;
  endfunction
endpackage

function int unit_count();
  int n;
  n++;
  return n;
endfunction

module sub;
  function int from_package();
    return p::count();
  endfunction

  function int from_unit();
    return unit_count();
  endfunction
endmodule

module top;
  sub a();
  sub b();

  initial begin
    $display("package %0d", a.from_package());
    $display("package %0d", b.from_package());
    $display("unit %0d", a.from_unit());
    $display("unit %0d", b.from_unit());
  end
endmodule
