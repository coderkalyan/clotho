// 16.12.11, "explicit form": in an initial procedure an assertion makes one
// attempt, and always makes that attempt check every tick.
module top;
  bit clk, a;
  bit [0:7] a_trace = 8'b1101_1011;
  int now, at, fail;

  initial assert property (@(posedge clk) always a) else begin fail++; at = now; end

  initial begin
    at = -1;
    for (int i = 0; i < 8; i++) begin
      now = i;
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("low at ticks 2 and 5: fail=%0d at=%0d", fail, at);
    $finish;
  end
endmodule
