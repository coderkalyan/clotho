// A coverpoint may pass a ref argument to a function that only reads it.
module top;
  bit v;
  function bit f(input bit i);
    return !i;
  endfunction
  covergroup cg (ref bit q);
    p: coverpoint f(q) { bins one = {1}; }
  endgroup
  cg c = new(v);
  initial begin
    v = 1;
    c.sample();
    $display("v=1: %0.0f", c.p.get_inst_coverage());
    v = 0;
    c.sample();
    $display("v=0: %0.0f", c.p.get_inst_coverage());
  end
endmodule
