// 19.7, 19.7.1: the options of a cross: the defaults, type options assigned before there is
// an instance and kept by new, or through an instance and shared by all, and instance
// options assigned for one instance, which stay when the covergroup's are assigned last.
module t;
  bit x, y;
  covergroup plain;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b;
  endgroup
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b;
  endgroup
  plain p;
  cg g1, g2;
  task show_type(string when_);
    $display("%s: type %0d %0d [%s]", when_, cg::c::type_option.weight,
             cg::c::type_option.goal, cg::c::type_option.comment);
  endtask
  initial begin
    p = new;
    $display("default: option %0d %0d [%s] %0d %0d %0d", p.c.option.weight,
             p.c.option.goal, p.c.option.comment, p.c.option.at_least,
             p.c.option.cross_num_print_missing, p.c.option.cross_retain_auto_bins);
    $display("default: type %0d %0d [%s]", plain::c::type_option.weight,
             plain::c::type_option.goal, plain::c::type_option.comment);
    cg::c::type_option.weight = 4;
    cg::c::type_option.goal = 70;
    cg::c::type_option.comment = "type";
    show_type("no instance");
    g1 = new;
    show_type("one instance");
    g2 = new;
    show_type("two instances");
    g1.c.option.weight = 7;
    g1.c.option.goal = 60;
    g1.c.option.comment = "cross";
    g1.c.option.at_least = 8;
    g1.c.option.cross_num_print_missing = 9;
    g1.option.at_least = 3;
    g1.option.cross_num_print_missing = 5;
    $display("g1 option: %0d %0d [%s] %0d %0d", g1.c.option.weight, g1.c.option.goal,
             g1.c.option.comment, g1.c.option.at_least,
             g1.c.option.cross_num_print_missing);
    $display("g2 option: %0d %0d [%s] %0d %0d", g2.c.option.weight, g2.c.option.goal,
             g2.c.option.comment, g2.c.option.at_least,
             g2.c.option.cross_num_print_missing);
    g1.c.type_option.goal = 50;
    $display("type goal assigned by g1: by type %0d, by g2 %0d",
             cg::c::type_option.goal, g2.c.type_option.goal);
  end
endmodule
