// 16.4.4: disabling the outermost scope of a procedure flushes its whole queue, both when
// the block has finished and the procedure waits for its next event (b2), and when it is
// suspended at a join and its own child does the disable (b4).
module top;
  bit a, clear;
  always @(a) begin : b2
    a2: assert #0 (0) else $display("a2 report");
    begin : inner
      a3: assert final (0) else $display("a3 report");
    end
  end
  always @(clear) begin : b3
    disable b2;
  end
  initial begin : b4
    #1;
    a4: assert #0 (0) else $display("a4 report");
    fork
      #0 disable b4;
    join
  end
  initial begin
    #1 a = 1;
    clear <= 1;
    #1 $display("time 2");
    a = 0;
    #1 $finish;
  end
endmodule
