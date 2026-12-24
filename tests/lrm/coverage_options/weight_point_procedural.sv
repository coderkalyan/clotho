// 19.7: a coverpoint weight assigned after sampling counts in the instance coverage.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { bins o = {1}; }
  endgroup
  cg g;
  initial begin
    g = new;
    x = 0;
    g.sample();
    $display("equal weights %0.2f", g.get_inst_coverage());
    g.a.option.weight = 3;
    $display("weights 3 and 1 %0.2f", g.get_inst_coverage());
  end
endmodule
