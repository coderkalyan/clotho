// 16.12.13: s_eventually p holds when p does at the current or any future tick,
// however late. An attempt succeeds once, and one tick can satisfy several.
module top;
  bit clk, start, a;
  int now, at, pass, fail;

  assert property (@(posedge clk) start |-> s_eventually a) else begin fail++; at = now; end
  cover property (@(posedge clk) start and (s_eventually a)) begin pass++; at = now; end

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
    run("only at the starting tick", 8'b1000_0000, 8'b1000_0000);
    run("not yet", 8'b1000_0000, 8'b0000_0000);
    run("then twice", 8'b0000_0000, 8'b0010_1000);
    run("three attempts", 8'b1110_0000, 8'b0000_1000);
    $finish;
  end
endmodule
