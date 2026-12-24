// 7.4.5, Table 7-1: an index equal to the size, a negative one, and any index of an
// empty or shrunk array read 0 for a 2-state type and x for a 4-state type.
module test;
  int d[];
  logic [3:0] l[];
  int i;
  initial begin
    i = 0;
    $display("empty %0d %b", d[i], l[i]);
    d = new[3];
    l = new[3];
    d[0] = 1;
    d[1] = 2;
    d[2] = 3;
    l[0] = 4'd1;
    l[1] = 4'd2;
    l[2] = 4'd3;
    i = 3;
    $display("size %0d %b", d[i], l[i]);
    i = -1;
    $display("negative %0d %b", d[i], l[i]);
    d = new[2](d);
    l = new[2](l);
    i = 2;
    $display("shrunk %0d %b", d[i], l[i]);
    d.delete();
    l.delete();
    i = 0;
    $display("deleted %0d %b", d[i], l[i]);
  end
endmodule
