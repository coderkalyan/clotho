// 16.17: expect blocks until the property succeeds, executes the pass statement once and goes on;
// the property is not evaluated any more.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    expect (@(posedge clk) a ##1 b)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
    $display("%0d after", $time);
  end

  initial begin
    tick(1, 0);
    tick(0, 1);
    tick(1, 0);  // would match again
    tick(0, 1);
    tick(0, 0);  // would fail
  end
endmodule
