// 4.6 b), 10.4.2, 9.4.5: updates released by an event keep the execution order between
// different variables, among themselves and with plain updates.
module top;
  logic clk = 0, b = 0;
  logic m [2] = '{0, 0};
  event e;
  int x = 0, y = 0, z = 0, w = 0;

  initial begin
    x <= @(posedge b) 1;
    x <= @(posedge m[0]) 2;
    b <= @(posedge clk) 1;
    m[0] <= @(posedge clk) 1;
    #1 clk <= 1;
    #1 $display("released variable, released element %0d", x);

    clk = 0;
    b = 0;
    m[0] = 0;
    y <= @(posedge m[0]) 1;
    y <= @(posedge b) 2;
    m[0] <= @(posedge clk) 1;
    b <= @(posedge clk) 1;
    #1 clk <= 1;
    #1 $display("released element, released variable %0d", y);

    b = 0;
    m[0] = 0;
    z <= @(posedge m[0]) 1;
    z <= @(posedge b) 2;
    m[0] <= @(e) 1;
    #1 -> e;
    b <= 1;
    #1 $display("released element, plain variable %0d", z);

    b = 0;
    m[0] = 0;
    w <= @(posedge b) 1;
    w <= @(posedge m[0]) 2;
    #1 b <= 1;
    m[0] <= @(e) 1;
    -> e;
    #1 $display("plain variable, released element %0d", w);
  end
endmodule
