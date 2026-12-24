// 16.14.1, 20.11: by default the pass statement is executed on a vacuous success too.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) a |-> b)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0, 0);
    tick(1, 0);
    tick(1, 1);
  end
endmodule
