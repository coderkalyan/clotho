// 13.4.2: an automatic function can be called by its hierarchical name, and runs
// in the instance the name leads to. The instances have no parameters, so that a
// tool may compile them as one module.
module sub;
  int base;

  function automatic int f(int a);
    return base + a;
  endfunction
endmodule

module top;
  sub u();
  sub v();

  initial begin
    u.base = 10;
    v.base = 20;
    $display("%0d %0d", u.f(1), v.f(2));
  end
endmodule
