// The number of bins may not come from a variable that is not an argument.
module test;
  bit [3:0] a;
  int lim;

  covergroup cg;
    cp: coverpoint a {
      bins b[lim] = {[0:3]};
    }
  endgroup

  cg c;

  initial begin
    lim = 2;
    c = new;
    c.sample();
  end
endmodule
