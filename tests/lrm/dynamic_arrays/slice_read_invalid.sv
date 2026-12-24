// 7.4.5, Table 7-1: a slice has a constant size, so one that lies wholly outside the
// array, or whose position has x bits, reads as that many nonexistent elements.
module test;
  logic [3:0] d[];
  logic [3:0] f[2];
  integer i;
  initial begin
    d = new[4];
    d[0] = 4'd1;
    d[1] = 4'd2;
    d[2] = 4'd3;
    d[3] = 4'd4;
    f = d[0:1];
    i = 4;
    f = d[i +: 2];
    $display("%b %b", f[0], f[1]);
    f = d[0:1];
    i = -2;
    f = d[i +: 2];
    $display("%b %b", f[0], f[1]);
    f = d[0:1];
    i = 'x;
    f = d[i +: 2];
    $display("%b %b", f[0], f[1]);
  end
endmodule
