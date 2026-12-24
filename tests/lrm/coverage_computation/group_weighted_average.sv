// 19.11, 19.11.3: a covergroup instance's coverage is the average of its items by
// option.weight. Without merge_instances, type_option.weight has no part in it nor in the
// covergroup's type coverage, which depends on the instances only.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va {
      option.weight = 3;
      type_option.weight = 1;
      bins x[] = {[0:1]};
    }
    b: coverpoint vb {
      option.weight = 1;
      type_option.weight = 4;
      bins y[] = {[0:1]};
    }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    va = 1;
    g.sample();
    $display("a %0.2f b %0.2f", g.a.get_inst_coverage(), g.b.get_inst_coverage());
    $display("inst %0.2f", g.get_inst_coverage());
    $display("type %0.2f", cg::get_coverage());
  end
endmodule
