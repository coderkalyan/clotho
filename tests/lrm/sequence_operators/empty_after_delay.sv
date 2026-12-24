// a ##n followed by an empty match is a ##(n-1) `true: it ends at the tick of a
// for ##1 and one tick later for ##2. b is true at ticks 1 and 2.
module top;
  bit clk, a, b;
  int tick;
  string one, two;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01100;

  cover sequence (@(posedge clk) a ##1 b[*0:1]) one = {one, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##2 b[*0:1]) two = {two, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("after ##1:%s", one);
    $display("after ##2:%s", two);
    $finish;
  end
endmodule
