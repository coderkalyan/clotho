// The output can be part of a vector: a bit, a part-select at a variable position, a
// part-select of an array element, a member of a packed structure. The string is cut on the
// left to the width of that part, and the other bits keep their values.
module output_select;
  logic [15:0] v;
  logic [15:0] m [0:3];
  struct packed {
    logic [3:0] a;
    logic [11:0] b;
  } p;
  int i;

  initial begin
    i = 2;
    v = 16'ha5a5;
    $sformat(v[3], "A");
    $display("bit %h", v);
    v = 16'ha5a5;
    $sformat(v[i +: 8], "8");
    $display("variable position %h", v);
    m[i] = 16'ha5a5;
    $swrite(m[i][7:0], "X");
    $display("part of element %h", m[i]);
    p = 16'ha5a5;
    $sformat(p.b, "ABC");
    $display("packed member %h", p);
  end
endmodule
