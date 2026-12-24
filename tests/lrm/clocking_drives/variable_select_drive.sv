// 14.16: a drive of a bit or a slice changes only the bits it selects. Bit 0,
// written procedurally between the drives, keeps its value.
module t;
  bit clk;
  logic [7:0] v = 0;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.v[2] <= 1;
    #1 $display("bit: %b", v);
    #1 v[0] = 1;
    @(cb);
    cb.v[7:4] <= 4'b1010;
    #1 $display("slice: %b", v);
  end
endmodule
