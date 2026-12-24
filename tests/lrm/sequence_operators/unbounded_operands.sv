// throughout and intersect hold over operands of open length too. The condition e
// is false only at tick 2, while the attempt from tick 0 waits for b at 3; the one
// from tick 4 is undisturbed. c ##[1:$] d ends at ticks 2 and 7, a ##[1:$] b from
// tick 0 at 3 and 7, so they share only the length up to tick 7.
module top;
  bit clk, a, b, c, d, e;
  int tick;
  string over_goto, over_delay, lengths;
  localparam bit [0:7] A = 8'b1000_1000;
  localparam bit [0:7] B = 8'b0001_0001;
  localparam bit [0:7] C = 8'b1000_0000;
  localparam bit [0:7] D = 8'b0010_0001;
  localparam bit [0:7] E = 8'b1101_1111;

  cover sequence (@(posedge clk) a ##1 (e throughout b[->1])) over_goto = {over_goto, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) e throughout (a ##[1:$] b)) over_delay = {over_delay, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) (a ##[1:$] b) intersect (c ##[1:$] d)) lengths = {lengths, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("throughout, goto:%s", over_goto);
    $display("throughout, delay:%s", over_delay);
    $display("intersect:%s", lengths);
    $finish;
  end
endmodule
