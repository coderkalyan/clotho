// 7.4.5, Table 7-1: an index with any x or z bit is invalid, even if every value it
// could stand for is in range.
module test;
  int d[];
  logic [3:0] l[];
  logic [3:0] i;
  initial begin
    d = new[2];
    l = new[2];
    d[0] = 1;
    d[1] = 2;
    l[0] = 4'd1;
    l[1] = 4'd2;
    i = 4'bxxxx;
    $display("%0d %b", d[i], l[i]);
    i = 4'b000x;
    $display("%0d %b", d[i], l[i]);
    i = 4'b000z;
    $display("%0d %b", d[i], l[i]);
  end
endmodule
