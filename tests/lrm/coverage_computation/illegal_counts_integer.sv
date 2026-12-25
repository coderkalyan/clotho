// 13.5.2: get_inst_coverage() takes ref int arguments (19.8); integer is not equivalent.
module t;
  int v;
  integer c, n;
  real r;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    r = g.get_inst_coverage(c, n);
  end
endmodule
