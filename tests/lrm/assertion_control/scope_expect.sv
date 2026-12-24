// 20.11, 9.3.5: the label of an expect statement creates a scope around it, which the list can name.
module top;
  bit clk;
  bit v = 1;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin : main
    $assertpassoff(0, top.main.e1);
    e1: expect (@(posedge clk) v) $display("e1 pass");
    #1;
    e2: expect (@(posedge clk) v) $display("e2 pass");
    #1 $display("done");
  end
endmodule
