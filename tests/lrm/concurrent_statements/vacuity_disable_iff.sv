// 16.14.8 ag): with a disable iff clause, the evaluation is still vacuous if that of the property is.
module top;
  bit clk, rst, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) disable iff (rst) a |-> b)
    $display("%0d nonvacuous", $time);
  else
    $display("%0d fail", $time);

  initial begin
    $assertvacuousoff;
    tick(1, 1);
    tick(0, 0);
  end
endmodule
