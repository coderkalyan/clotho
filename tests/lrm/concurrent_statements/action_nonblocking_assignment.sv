// 4.4.2.8, 4.5: a nonblocking assignment in an action block updates in the Re-NBA region,
// before the design process that the action wakes runs in the Active region. With a delay it
// updates at the later time.
module top;
  bit clk, a, flag, q, r;

  assert property (@(posedge clk) a) begin
    flag = 1;
    q <= 1;
    r <= #3 1;
  end else $display("fail");

  always @(flag) $display("%0d flag=%0d q=%0d r=%0d", $time, flag, q, r);
  always @(r) $display("%0d r=%0d", $time, r);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
