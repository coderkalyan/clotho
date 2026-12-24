// Table 19-2: each instance option set in the definition of a covergroup and a coverpoint,
// at the levels that allow it.
module t;
  bit x;
  covergroup cg;
    option.name = "inst";
    option.weight = 2;
    option.goal = 90;
    option.comment = "group";
    option.at_least = 3;
    option.auto_bin_max = 32;
    option.cross_num_print_missing = 4;
    option.cross_retain_auto_bins = 0;
    option.detect_overlap = 1;
    option.per_instance = 1;
    option.get_inst_coverage = 1;
    a: coverpoint x {
      option.weight = 5;
      option.goal = 80;
      option.comment = "point";
      option.at_least = 6;
      option.auto_bin_max = 16;
      option.detect_overlap = 0;
    }
  endgroup
  cg g;
  initial begin
    g = new;
    $display("group name=%s", g.option.name);
    $display("group weight=%0d", g.option.weight);
    $display("group goal=%0d", g.option.goal);
    $display("group comment=%s", g.option.comment);
    $display("group at_least=%0d", g.option.at_least);
    $display("group auto_bin_max=%0d", g.option.auto_bin_max);
    $display("group cross_num_print_missing=%0d", g.option.cross_num_print_missing);
    $display("group cross_retain_auto_bins=%0d", g.option.cross_retain_auto_bins);
    $display("group detect_overlap=%0d", g.option.detect_overlap);
    $display("group per_instance=%0d", g.option.per_instance);
    $display("group get_inst_coverage=%0d", g.option.get_inst_coverage);
    $display("point weight=%0d", g.a.option.weight);
    $display("point goal=%0d", g.a.option.goal);
    $display("point comment=%s", g.a.option.comment);
    $display("point at_least=%0d", g.a.option.at_least);
    $display("point auto_bin_max=%0d", g.a.option.auto_bin_max);
    $display("point detect_overlap=%0d", g.a.option.detect_overlap);
  end
endmodule
