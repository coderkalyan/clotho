// 13.4.2: an automatic function can be called by its hierarchical name, and runs
// in the instance the name leads to.
module sub #(parameter int BASE = 0);
  function automatic int f(int a);
    return BASE + a;
  endfunction
endmodule

module top;
  sub #(10) u();
  sub #(20) v();

  initial $display("%0d %0d", u.f(1), v.f(2));
endmodule
