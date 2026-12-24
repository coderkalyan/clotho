// 14.16: an event control is not allowed in a synchronous drive.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    cb.v <= @(negedge clk) 1;
  end
endmodule
