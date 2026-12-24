// 19.7.1: a coverpoint's option.weight counts in the instance coverage, its
// type_option.weight in the merged type coverage, as defined and as assigned after
// sampling. Only a is covered.
module t;
  bit x;
  covergroup cg;
    type_option.merge_instances = 1;
    option.get_inst_coverage = 1;
    a: coverpoint x { option.weight = 1; type_option.weight = 3; bins z = {0}; }
    b: coverpoint x { option.weight = 3; type_option.weight = 1; bins o = {1}; }
  endgroup
  cg g;
  initial begin
    g = new;
    x = 0;
    g.sample();
    $display("defined: instance %0.2f, type %0.2f",
             g.get_inst_coverage(), cg::get_coverage());
    g.a.option.weight = 7;
    $display("option.weight assigned: instance %0.2f, type %0.2f",
             g.get_inst_coverage(), cg::get_coverage());
    cg::a::type_option.weight = 1;
    $display("type_option.weight assigned: instance %0.2f, type %0.2f",
             g.get_inst_coverage(), cg::get_coverage());
  end
endmodule
