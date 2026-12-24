// The clock of a sampled value function in a let is inferred where the let is used.
module top;
  bit a, b;
  int v = 0;

  let back(x, k) = $past(x, k);

  always @(posedge a)
    $display("a at %0d: past=%0d two back=%0d", $time, back(v, 1), back(v, 2));
  always @(posedge b)
    $display("b at %0d: past=%0d two back=%0d", $time, back(v, 1), back(v, 2));

  initial begin
    v = 1;
    #10 a = 1;                // 10: v=1
    #5 a = 0; v = 2;
    #5 b = 1;                 // 20: v=2
    #5 b = 0; v = 3;
    #5 a = 1;                 // 30: v=3
    #5 a = 0; v = 4;
    #5 b = 1;                 // 40: v=4
    #5 b = 0; v = 5;
    #5 a = 1;                 // 50: v=5
    #5 a = 0; v = 6;
    #5 b = 1;                 // 60: v=6
    #5;
  end
endmodule
