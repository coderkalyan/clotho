// 4.6 b), 10.4.2, 9.4.5: a control on a select or an expression occurs with the update
// of its operand, in order with the updates of other variables.
module top;
  logic [3:0] a = 4'h0;
  logic b = 0, k = 1;
  int x = 0, y = 0, z = 0, w = 0;

  initial begin
    x <= @(posedge a[0]) 1;
    x <= @(posedge b) 2;
    #1 a <= 1;
    b <= 1;
    #1 $display("select, variable %0d", x);

    a = 0;
    b = 0;
    y <= @(posedge b) 1;
    y <= @(posedge a[0]) 2;
    #1 b <= 1;
    a <= 1;
    #1 $display("variable, select %0d", y);

    a = 0;
    b = 0;
    z <= @(posedge (a[0] & k)) 1;
    z <= @(posedge b) 2;
    #1 a <= 1;
    b <= 1;
    #1 $display("expression, variable %0d", z);

    a = 0;
    b = 0;
    w <= @(posedge b) 1;
    w <= @(posedge (a[0] & k)) 2;
    #1 b <= 1;
    a <= 1;
    #1 $display("variable, expression %0d", w);
  end
endmodule
