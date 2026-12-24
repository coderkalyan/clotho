// 10.4.2, 4.9.4: every index in the target is evaluated together with the right-hand
// side; changing it before the update does not move the target.
module top;
  int a [0:3];
  logic [7:0] v;
  logic [3:0][7:0] p;
  int i, j, m, n;

  initial begin
    a = '{0, 0, 0, 0};
    v = 8'h00;
    p = 32'h00000000;
    i = 1;
    j = 4;
    m = 2;
    n = 4;
    a[i] <= 7;
    v[j +: 4] <= 4'ha;
    p[m][n +: 4] <= 4'ha;
    i = 2;
    j = 0;
    m = 0;
    n = 0;
    #1;
    $display("element %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $display("part %h", v);
    $display("part of packed element %h", p);
  end
endmodule
