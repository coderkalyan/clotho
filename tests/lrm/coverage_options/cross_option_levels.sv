// Tables 19-2 and 19-4: the options a cross may set in its definition, instance and type
// options side by side (c), and what a cross that sets none has from the covergroup (d):
// at_least, cross_num_print_missing and cross_retain_auto_bins are defaults for it;
// weight, goal, comment and the type options are not.
module t;
  bit x, y;
  covergroup cg;
    option.weight = 2;
    option.goal = 90;
    option.comment = "group";
    option.at_least = 3;
    option.cross_num_print_missing = 4;
    option.cross_retain_auto_bins = 0;
    type_option.weight = 5;
    type_option.goal = 80;
    type_option.comment = "group type";
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.weight = 7;
      option.goal = 70;
      option.comment = "cross";
      option.at_least = 8;
      option.cross_num_print_missing = 9;
      option.cross_retain_auto_bins = 1;
      type_option.weight = 6;
      type_option.goal = 60;
      type_option.comment = "cross type";
    }
    d: cross a, b;
  endgroup
  cg g;
  initial begin
    g = new;
    $display("own weight=%0d", g.c.option.weight);
    $display("own goal=%0d", g.c.option.goal);
    $display("own comment=%s", g.c.option.comment);
    $display("own at_least=%0d", g.c.option.at_least);
    $display("own cross_num_print_missing=%0d", g.c.option.cross_num_print_missing);
    $display("own cross_retain_auto_bins=%0d", g.c.option.cross_retain_auto_bins);
    $display("own type weight=%0d", cg::c::type_option.weight);
    $display("own type goal=%0d", cg::c::type_option.goal);
    $display("own type comment=%s", cg::c::type_option.comment);
    $display("unset weight=%0d", g.d.option.weight);
    $display("unset goal=%0d", g.d.option.goal);
    $display("unset comment=[%s]", g.d.option.comment);
    $display("unset at_least=%0d", g.d.option.at_least);
    $display("unset cross_num_print_missing=%0d", g.d.option.cross_num_print_missing);
    $display("unset cross_retain_auto_bins=%0d", g.d.option.cross_retain_auto_bins);
    $display("unset type weight=%0d", cg::d::type_option.weight);
    $display("unset type goal=%0d", cg::d::type_option.goal);
    $display("unset type comment=[%s]", cg::d::type_option.comment);
  end
endmodule
