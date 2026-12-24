// 19.10: option of a covergroup and a coverpoint is a structure with these members in this
// order. Streaming it gives the members' bits in declaration order (11.4.14.1).
module t;
  bit x;
  covergroup cg;
    option.name = "NM";
    option.weight = 2;
    option.goal = 3;
    option.comment = "CG";
    option.at_least = 4;
    option.auto_bin_max = 5;
    option.cross_num_print_missing = 6;
    option.per_instance = 1;
    a: coverpoint x {
      option.weight = 7;
      option.goal = 8;
      option.comment = "CP";
      option.at_least = 9;
      option.auto_bin_max = 10;
      option.detect_overlap = 1;
    }
  endgroup
  cg g;
  bit [15:0] name_, comment;
  int weight, goal, at_least, bin_max, missing;
  bit retain, overlap, per_inst, get_inst;
  initial begin
    g = new;
    {>>{name_, weight, goal, comment, at_least, bin_max, missing,
        retain, overlap, per_inst, get_inst}} = {>>{g.option}};
    $display("group %s %0d %0d %s %0d %0d %0d %b%b%b%b", name_, weight, goal, comment,
             at_least, bin_max, missing, retain, overlap, per_inst, get_inst);
    {>>{weight, goal, comment, at_least, bin_max, overlap}} = {>>{g.a.option}};
    $display("point %0d %0d %s %0d %0d %b", weight, goal, comment, at_least, bin_max,
             overlap);
  end
endmodule
