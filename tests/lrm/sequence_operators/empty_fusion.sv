// An empty match does not combine with ##0, on either side, so b[*0:1] has to
// match b here. c is true without b at tick 1 and with b at tick 3.
module top;
  bit clk, b, c;
  int tick;
  string first, last;
  localparam bit [0:4] B = 5'b00010;
  localparam bit [0:4] C = 5'b01010;

  cover property (@(posedge clk) b[*0:1] ##0 c) first = {first, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) c ##0 b[*0:1]) last = {last, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("before ##0:%s", first);
    $display("after ##0:%s", last);
    $finish;
  end
endmodule
