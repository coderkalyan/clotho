// 4.6, 10.4.2, 9.4.2, 9.4.5: two updates of one variable are performed on either side
// of an update of another that was executed between them.
module top;
  logic a = 0, b = 0;
  logic m [2] = '{0, 0};
  int p = 0, q = 0, r = 0, t = 0;

  initial begin
    p <= @(posedge a) 1;
    p <= @(posedge b) 2;
    q <= @(posedge b) 1;
    q <= @(negedge a) 2;
    #1 a <= 1;
    b <= 1;
    a <= 0;
    #1 $display("variable %0d %0d a=%b", p, q, a);

    b = 0;
    r <= @(posedge m[0]) 1;
    r <= @(posedge b) 2;
    t <= @(posedge b) 1;
    t <= @(negedge m[0]) 2;
    #1 m[0] <= 1;
    b <= 1;
    m[0] <= 0;
    #1 $display("element %0d %0d m0=%b", r, t, m[0]);
  end
endmodule
