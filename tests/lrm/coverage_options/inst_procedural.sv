// 19.7: the instance options of a covergroup and a coverpoint that may be assigned after
// construction, also over a value set in the definition (goal). Only the instance
// assigned to changes, and coverpoints with their own at_least keep it when the
// covergroup's is assigned last.
module t;
  bit x, y;
  covergroup cg;
    option.goal = 50;
    a: coverpoint x;
    b: coverpoint y { option.at_least = 5; }
  endgroup
  cg g1, g2;
  initial begin
    g1 = new;
    g2 = new;
    g1.a.option.weight = 5;
    g1.a.option.goal = 80;
    g1.a.option.comment = "point";
    g1.a.option.at_least = 6;
    g1.option.name = "renamed";
    g1.option.weight = 2;
    g1.option.goal = 90;
    g1.option.comment = "group";
    g1.option.at_least = 3;
    g1.option.cross_num_print_missing = 4;
    $display("g1 name=%s", g1.option.name);
    $display("g1 group %0d %0d [%s] %0d %0d", g1.option.weight, g1.option.goal,
             g1.option.comment, g1.option.at_least, g1.option.cross_num_print_missing);
    $display("g1 point a %0d %0d [%s] %0d", g1.a.option.weight, g1.a.option.goal,
             g1.a.option.comment, g1.a.option.at_least);
    $display("g1 point b at_least=%0d", g1.b.option.at_least);
    $display("g2 group %0d %0d [%s] %0d %0d", g2.option.weight, g2.option.goal,
             g2.option.comment, g2.option.at_least, g2.option.cross_num_print_missing);
    $display("g2 point a %0d %0d [%s] %0d", g2.a.option.weight, g2.a.option.goal,
             g2.a.option.comment, g2.a.option.at_least);
  end
endmodule
