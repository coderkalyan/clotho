// Table 19-1: option.get_inst_coverage applies only when merge_instances is set. Without
// it get_inst_coverage() is the instance's own, whatever the options' defaults.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
  endgroup
  cg g1, g2;
  initial begin
    g1 = new;
    g2 = new;
    x = 0;
    g1.sample();
    $display("type %0.2f", cg::get_coverage());
    $display("g1 %0.2f", g1.get_inst_coverage());
    $display("g2 %0.2f", g2.get_inst_coverage());
  end
endmodule
