// 19.8: get_inst_coverage() can only be invoked on an instance.
module t;
  int v;
  real r;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    r = cg::get_inst_coverage();
  end
endmodule
