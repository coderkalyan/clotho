// Bins may not use a ref argument of the covergroup.
module test;
  bit [3:0] a;
  int lim;

  covergroup cg (ref int hi);
    cp: coverpoint a {
      bins b = {[0:hi]};
    }
  endgroup

  cg c;

  initial begin
    lim = 3;
    c = new(lim);
    c.sample();
  end
endmodule
