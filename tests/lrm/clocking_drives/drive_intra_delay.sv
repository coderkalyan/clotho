// 14.16: a # delay is not allowed in a synchronous drive.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    cb.v <= #4 1;
  end
endmodule
