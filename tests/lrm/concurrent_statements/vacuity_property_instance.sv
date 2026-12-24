// 16.14.8 i): an instance of a property is as vacuous as its body.
module top;
  bit clk, a, b;

  property implies_now(x, y);
    x |-> y;
  endproperty

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) implies_now(a, b))
    $display("%0d nonvacuous", $time);
  else
    $display("%0d fail", $time);

  initial begin
    $assertvacuousoff;
    tick(0, 0);
    tick(1, 1);
  end
endmodule
