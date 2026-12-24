// 14.16.2: a procedural assignment to an output variable is legal, and its value
// holds through a cycle without a drive. The next drive assigns the variable even
// though it repeats the value of the previous drive.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    cb.v <= 1;
    #2 v = 0;
    @(cb);
    @(cb);
    cb.v <= 1;
  end
endmodule
