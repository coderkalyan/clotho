// 16.12.11: always p requires p at every current or future tick. It has no
// result while p holds, and a single failure at the tick where p does not.
module top;
  bit clk, start, a;
  int now, at, pass, fail;

  assert property (@(posedge clk) start |-> always a) else begin fail++; at = now; end
  cover property (@(posedge clk) start and (always a)) begin pass++; at = now; end

  // Leftmost bit first, one bit per tick. "at" is the tick of the last result.
  task run(string what, bit [0:7] start_trace, bit [0:7] a_trace);
    pass = 0;
    fail = 0;
    at = -1;
    for (int i = 0; i < 8; i++) begin
      now = i;
      start = start_trace[i];
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d at=%0d", what, pass, fail, at);
  endtask

  initial begin
    run("high so far", 8'b1000_0000, 8'b1111_1111);
    run("then low twice", 8'b0000_0000, 8'b1110_1011);
    run("low only at the starting tick", 8'b1000_0000, 8'b0111_1111);
    $finish;
  end
endmodule
