// A with expression is not allowed for a real bin.
module test;
  real r;

  covergroup cg;
    cp: coverpoint r {
      bins b = {[1.0:4.0]} with (item > 2.0);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
