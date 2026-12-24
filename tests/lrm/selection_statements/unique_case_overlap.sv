// 12.5.3: with two matching items, only the statement of the one that appears
// first executes. The process then resumes from an event control in the same
// time step, which discards the violation report (12.5.3.1, 12.4.2.1).
module top;
  int v = 2, p = 1, q = 2, r = 2;
  event e;

  initial begin
    unique case (v)
      p: $display("p");
      q: $display("q");
      r: $display("r");
    endcase
    @(e) $display("resumed");
  end

  initial #0 -> e;
endmodule
