// 16.17: the expect statement of each module instance has its own evaluation and unblocks its own process.
module waiter #(parameter int ID = 0) (input logic clk, input logic b);
  initial begin
    expect (@(posedge clk) ##[1:5] b)
      $display("%0d pass %0d", $time, ID);
    else
      $display("%0d fail %0d", $time, ID);
    $display("%0d after %0d", $time, ID);
  end
endmodule

module top;
  bit clk, b0, b1;

  waiter #(0) u0(clk, b0);
  waiter #(1) u1(clk, b1);

  task tick(bit v0, bit v1);
    b0 = v0; b1 = v1;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(0, 0);
    tick(0, 0);
    tick(1, 0);
    tick(0, 1);
  end
endmodule
