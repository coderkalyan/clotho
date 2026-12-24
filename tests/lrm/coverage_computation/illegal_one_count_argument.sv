// 19.8: the optional arguments of get_coverage() are a pair; one alone is an error.
module t;
  int v;
  int c;
  real r;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    r = g.get_coverage(c);
  end
endmodule
