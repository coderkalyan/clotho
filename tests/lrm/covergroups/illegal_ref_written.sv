// A covergroup cannot modify a ref argument.
module top;
  bit v;
  function bit f(output bit o);
    o = 1;
    return 1;
  endfunction
  covergroup cg (ref bit q);
    p: coverpoint f(q) { bins one = {1}; }
  endgroup
  cg c = new(v);
endmodule
