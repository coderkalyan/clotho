module top;
  int d [7:0] = '{7, 6, 5, 4, 3, 2, 1, 0};
  int u [0:7] = '{0, 1, 2, 3, 4, 5, 6, 7};
  int t [3];
  logic signed [1:0] n;
  logic [1:0] k;
  int i;
  initial begin
    i = 2;
    t = d[i +: 3];
    $display("d+ %0d %0d %0d", t[0], t[1], t[2]);
    t = u[i +: 3];
    $display("u+ %0d %0d %0d", t[0], t[1], t[2]);
    i = 5;
    t = d[i -: 3];
    $display("d- %0d %0d %0d", t[0], t[1], t[2]);
    t = u[i -: 3];
    $display("u- %0d %0d %0d", t[0], t[1], t[2]);
    n = 2'sd1;
    t = u[n +: 3];
    $display("signed 2-bit base %0d %0d %0d", t[0], t[1], t[2]);
    k = 2'd3;
    t = u[k +: 3];
    $display("unsigned 2-bit base %0d %0d %0d", t[0], t[1], t[2]);
  end
endmodule
