// A nonblocking update is itself an event that releases a pending assignment.
module t;
  bit clk = 0, x = 0, w = 0;
  int q = 1, v = 0;
  initial begin
    q <= @(posedge clk) 2;
    clk <= 1;
    w <= 1;
    w <= @(posedge w) 0;
    x <= #1 1;
    x <= @(posedge x) 0;
    v <= #1 1;
    v <= @(v) 5;
    v <= @(v) 6;
    #2 $display("plain update q=%0d", q);
    $display("plain update of the target w=%b", w);
    $display("delayed update of the target x=%b", x);
    $display("two released v=%0d", v);
  end
endmodule
