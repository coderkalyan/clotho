// 19.7: option expressions are evaluated when each instance is created, and only then.
module t;
  bit x;
  int w;
  covergroup cg(string s);
    option.weight = w;
    option.comment = s;
    a: coverpoint x { option.goal = w + 10; }
  endgroup
  cg g1, g2;
  initial begin
    w = 2;
    g1 = new("first");
    w = 5;
    g2 = new("second");
    w = 9;
    $display("g1 weight=%0d comment=%s point goal=%0d",
             g1.option.weight, g1.option.comment, g1.a.option.goal);
    $display("g2 weight=%0d comment=%s point goal=%0d",
             g2.option.weight, g2.option.comment, g2.a.option.goal);
  end
endmodule
