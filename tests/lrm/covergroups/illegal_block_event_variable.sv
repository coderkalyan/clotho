// A block event names a block, task, function or method, not a variable.
module top;
  bit v;
  covergroup cg
    @@(begin v);
    one: coverpoint v { bins b = {1}; }
  endgroup
endmodule
