// 4.6 b), 10.4.2, 9.4.5: the update of a statement executed at time 0 and released by an
// edge precedes that of a statement which a process woken by the edge executes.
module top;
  logic clk = 0, b = 0;
  logic m [2] = '{0, 0};
  int r = 0, x = 0;

  always @(posedge clk) begin
    r <= 5;
    m[0] <= 1;
  end

  initial begin
    x <= @(posedge b) 1;
    x <= @(posedge m[0]) 2;
    r <= @(posedge clk) 1;
    b <= @(posedge clk) 1;
    #1 clk <= 1;
    #1 $display("same variable %0d", r);
    $display("different variables %0d", x);
  end
endmodule
