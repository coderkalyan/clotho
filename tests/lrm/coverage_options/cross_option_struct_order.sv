// 19.10: option of a cross is a structure with these members in this order. Streaming it
// gives the members' bits in declaration order (11.4.14.1).
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.weight = 11;
      option.goal = 12;
      option.comment = "CX";
      option.at_least = 13;
      option.cross_num_print_missing = 14;
    }
  endgroup
  cg g;
  bit [15:0] comment;
  int weight, goal, at_least, missing;
  bit retain;
  initial begin
    g = new;
    {>>{weight, goal, comment, at_least, missing, retain}} = {>>{g.c.option}};
    $display("cross %0d %0d %s %0d %0d %b", weight, goal, comment, at_least, missing,
             retain);
  end
endmodule
