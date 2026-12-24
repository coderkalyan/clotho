// 16.17, 9.6.3: terminating a process blocked in an expect ends its evaluation; the next execution
// of the same statement starts a new one.
module top;
  bit clk, a;

  task wait_a();
    expect (@(posedge clk) a ##1 a ##1 a)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
  endtask

  initial begin
    fork
      wait_a();  // begins at 5, would pass at 25
      #12 $display("%0d timeout", $time);
    join_any
    disable fork;
    wait_a();  // begins at 15
  end

  initial begin
    a = 1;
    repeat (5) begin
      #5 clk = 1;
      #5 clk = 0;
    end
  end
endmodule
