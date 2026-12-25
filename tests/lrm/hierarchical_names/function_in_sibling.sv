// 23.8: the search looks in enclosing modules, not in the instances beside the caller.
module child;
  int r;
  initial #1 r = f();
endmodule

module other;
  function int f();
    return 1;
  endfunction
endmodule

module top;
  other o();
  child c();
endmodule
