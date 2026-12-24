// 19.8 (Table 19-5): set_inst_name() cannot be called on a cross.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va { bins x = {0}; }
    b: coverpoint vb { bins y = {0}; }
    ab: cross a, b;
  endgroup
  cg g = new;
  initial begin
    g.set_inst_name("group");
    g.ab.set_inst_name("cross");
  end
endmodule
