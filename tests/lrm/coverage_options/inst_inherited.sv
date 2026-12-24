// 19.7, Table 19-2: which covergroup options are defaults for the coverpoints. weight, goal
// and comment are not.
module t;
  bit x;
  covergroup cg;
    option.weight = 2;
    option.goal = 90;
    option.comment = "group";
    option.at_least = 3;
    option.auto_bin_max = 16;
    option.detect_overlap = 1;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    $display("point weight=%0d", g.a.option.weight);
    $display("point goal=%0d", g.a.option.goal);
    $display("point comment=[%s]", g.a.option.comment);
    $display("point at_least=%0d", g.a.option.at_least);
    $display("point auto_bin_max=%0d", g.a.option.auto_bin_max);
    $display("point detect_overlap=%0d", g.a.option.detect_overlap);
  end
endmodule
