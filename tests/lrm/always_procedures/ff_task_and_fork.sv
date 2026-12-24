// 9.2.2.4: always_ff may call a task that has timing controls, and may contain a
// fork that has none. The clause leaves both open; it is a ruling.
module top;
  logic clk = 0;
  int d = 5;
  int q, r, s;

  task pause();
    #1 $display("task done at %0d", $time);
  endtask

  always_ff @(posedge clk) begin
    q <= d;
    pause();
  end

  always_ff @(posedge clk)
    fork
      r <= d;
      s <= d + 1;
    join

  initial begin
    #1 clk = 1;
    #2 $display("q=%0d r=%0d s=%0d", q, r, s);
  end
endmodule
