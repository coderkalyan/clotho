// 16.17, 20.11: a vacuous success unblocks an expect and by default executes its pass statement.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    expect (@(posedge clk) a |-> b)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
    $display("%0d after", $time);
  end

  initial begin
    tick(0, 0);
    tick(1, 1);
  end
endmodule
