// Tables 19-1 and 19-3: 0 is a weight, not a missing one. The uncovered item counts in
// neither the instance nor the type coverage.
module t;
  bit x;
  covergroup cg;
    type_option.merge_instances = 1;
    option.get_inst_coverage = 1;
    a: coverpoint x { option.weight = 0; type_option.weight = 0; bins o = {1}; }
    b: coverpoint x { bins z = {0}; }
  endgroup
  cg g;
  initial begin
    g = new;
    x = 0;
    g.sample();
    $display("weights %0d %0d", g.a.option.weight, cg::a::type_option.weight);
    $display("instance %0.2f", g.get_inst_coverage());
    $display("type %0.2f", cg::get_coverage());
  end
endmodule
