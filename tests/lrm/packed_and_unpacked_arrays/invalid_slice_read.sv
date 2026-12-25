module top;
  logic [7:0] a [0:3] = '{8'h10, 8'h11, 8'h12, 8'h13};
  logic [7:0] d [3:0] = '{8'h23, 8'h22, 8'h21, 8'h20};
  int n [0:3] = '{10, 11, 12, 13};
  logic [7:0] t [2];
  logic [7:0] r [3];
  int u [2];
  int v [3];
  logic [1:0] k;
  int i;
  initial begin
    i = 3;
    t = a[i +: 2];
    $display("3 +: 2 = %h %h", t[0], t[1]);
    t = d[i +: 2];
    $display("3 +: 2 descending = %h %h", t[0], t[1]);
    u = n[i +: 2];
    $display("3 +: 2 2-state = %0d %0d", u[0], u[1]);
    i = -1;
    t = a[i +: 2];
    $display("-1 +: 2 = %h %h", t[0], t[1]);
    i = 1;
    r = a[i -: 3];
    $display("1 -: 3 = %h %h %h", r[0], r[1], r[2]);
    v = n[i -: 3];
    $display("1 -: 3 2-state = %0d %0d %0d", v[0], v[1], v[2]);
    i = 4;
    r = a[i -: 3];
    $display("4 -: 3 = %h %h %h", r[0], r[1], r[2]);
    t = a[i +: 2];
    $display("4 +: 2 = %h %h", t[0], t[1]);
    k = 2'b0x;
    t = a[k +: 2];
    $display("x +: 2 = %h %h", t[0], t[1]);
    k = 2'bz1;
    t = a[k +: 2];
    $display("z +: 2 = %h %h", t[0], t[1]);
  end
endmodule
