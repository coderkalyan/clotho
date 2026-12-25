// 20.11, 16.14.8: $assertvacuousoff stops the pass action of an expect on vacuous success only.
module top;
  bit clk, a, b;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin
    $assertvacuousoff;
    expect (@(posedge clk) a |-> b) $display("vacuous pass");
    #1 $display("first done");
    a = 1;
    b = 1;
    expect (@(posedge clk) a |-> b) $display("nonvacuous pass");
    #1 $display("second done");
  end
endmodule
