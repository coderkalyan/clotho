// 16.17, example wait_for: the property can refer to automatic variables, and the action block
// has finished when the task returns.
module top;
  bit clk;
  integer data;

  task automatic wait_for(integer value, output bit success);
    expect (@(posedge clk) ##[1:10] data == value) success = 1;
    else success = 0;
  endtask

  initial begin
    bit ok;
    wait_for(23, ok);  // attempt begins at tick 1; tick 3 matches
    $display("%0d ok=%0d", $time, ok);
    wait_for(99, ok);  // attempt begins at tick 4; tick 14 is the last chance
    $display("%0d ok=%0d", $time, ok);
  end

  initial
    for (int i = 1; i <= 15; i++) begin
      data = 20 + i;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
