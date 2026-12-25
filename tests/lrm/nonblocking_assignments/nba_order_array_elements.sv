// 4.6 b), 10.4.2, 9.4.5: updates of array elements and of plain variables have one order.
module top;
  logic m [4] = '{0, 0, 0, 0};
  logic a = 0;
  int i = 0;
  int x = 0, y = 0, p = 0, q = 0;

  initial begin
    x <= @(posedge m[0]) 1;
    x <= @(posedge a) 2;
    #1 m[i] <= 1;
    a <= 1;
    #1 $display("element, variable %0d", x);

    m[0] = 0;
    a = 0;
    y <= @(posedge a) 1;
    y <= @(posedge m[0]) 2;
    #1 a <= 1;
    m[i] <= 1;
    #1 $display("variable, element %0d", y);

    m[0] = 0;
    a = 0;
    p <= @(posedge m[3]) 1;
    p <= @(posedge a) 2;
    q <= @(posedge a) 1;
    q <= @(posedge m[0]) 2;
    #1 m[3] <= 1;
    a <= 1;
    m[0] <= 1;
    #1 $display("element, variable, lower element %0d %0d", p, q);
  end
endmodule
