// 16.14.8 d): not p is nonvacuous if, and only if, p is.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) not (not (a |-> b)))
    $display("%0d nonvacuous", $time);
  else
    $display("%0d fail", $time);

  initial begin
    $assertvacuousoff;
    tick(0, 0);
    tick(1, 1);
    tick(1, 0);
  end
endmodule
