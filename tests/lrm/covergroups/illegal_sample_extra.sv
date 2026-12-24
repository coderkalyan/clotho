// The default sample() has no arguments.
module top;
  bit x;
  covergroup cg;
    one: coverpoint x { bins b = {1}; }
  endgroup
  cg c = new;
  initial c.sample(1);
endmodule
