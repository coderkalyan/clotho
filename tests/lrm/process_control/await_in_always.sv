// 9.7, 9.4.2: while an always procedure is blocked in await(), its leading event control
// is not waiting. The edges at 3 and 7 neither release it nor start a pass.
module t;
  process target[2];
  bit clk = 0;
  int n = 0;

  initial begin
    target[0] = process::self();
    #4;
  end

  initial begin
    target[1] = process::self();
    #8;
  end

  always @(posedge clk) begin
    $display("pass began at %0d", $time);
    target[n].await();
    $display("await returned at %0d", $time);
    n = n + 1;
  end

  initial begin
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
  end
endmodule
