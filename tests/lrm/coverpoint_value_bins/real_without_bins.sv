// A real coverpoint has no automatic bins and must define a bin.
module test;
  real r;

  covergroup cg;
    cp: coverpoint r;
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
