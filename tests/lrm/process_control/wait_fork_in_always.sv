// 9.6.1, 9.4.2: while an always procedure is blocked in wait fork, its leading event
// control is not waiting. The edge at 3 neither releases it nor starts a pass.
module t;
  bit clk = 0;

  always @(posedge clk) begin
    fork
      #3;
    join_none
    wait fork;
    $display("wait fork returned at %0d", $time);
  end

  initial begin
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
  end
endmodule
