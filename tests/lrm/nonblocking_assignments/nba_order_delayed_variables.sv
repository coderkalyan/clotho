// 4.6 b), 10.4.2, 4.9.4, 9.4.5: updates of different variables due at one time are
// performed in the order the statements were executed, whatever the delays.
module top;
  logic a = 0;
  logic m [2] = '{0, 0};
  int x = 0, y = 0, z = 0, w = 0;

  initial begin
    x <= @(posedge a) 1;
    x <= @(posedge m[0]) 2;
    a <= #2 1;
    #2 m[0] <= 1;
    #1 $display("delayed, plain %0d", x);

    a = 0;
    m[0] = 0;
    y <= @(posedge m[0]) 1;
    y <= @(posedge a) 2;
    m[0] <= #4 1;
    #2 a <= #2 1;
    #3 $display("long delay, short delay %0d", y);

    a = 0;
    m[0] = 0;
    z <= @(posedge a) 1;
    z <= @(posedge m[0]) 2;
    a <= #0 1;
    m[0] <= 1;
    #1 $display("zero delay, plain %0d", z);

    a = 0;
    m[0] = 0;
    w <= @(posedge m[0]) 1;
    w <= @(posedge a) 2;
    m[0] <= 1;
    a <= #0 1;
    #1 $display("plain, zero delay %0d", w);
  end
endmodule
