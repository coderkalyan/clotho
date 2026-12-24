// A string target waits for the second edge and takes the value from the start.
module t;
  bit clk = 0;
  string s = "none", s_src = "old";
  initial begin
    s <= repeat (2) @(posedge clk) s_src;
    s_src = "new";
    #1 clk = 1;
    #1 $display("edge 1 string=%s", s);
    clk = 0;
    #1 clk = 1;
    #1 $display("edge 2 string=%s", s);
  end
endmodule
