// 7.4.5, Table 7-1: a nonexistent fixed-size subarray reads as an array of nonexistent
// elements; an index past the end of an existing one does not reach into the next.
module test;
  logic [3:0] d[][2];
  logic [3:0] f[2];
  int i;
  initial begin
    d = new[2];
    d[0][0] = 4'd1;
    d[0][1] = 4'd2;
    d[1][0] = 4'd3;
    d[1][1] = 4'd4;
    f[0] = 4'd5;
    f[1] = 4'd6;
    i = 2;
    f = d[i];
    $display("%b %b", f[0], f[1]);
    $display("%b", d[0][i]);
  end
endmodule
