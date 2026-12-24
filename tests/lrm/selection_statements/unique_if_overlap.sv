// 12.4.2: with two true conditions, only the statement of the one that appears
// first executes. The process then resumes from an event control in the same
// time step, which discards the violation report (12.4.2.1).
module top;
  logic a = 0, b = 1, c = 1;
  event e;

  initial begin
    unique if (a) $display("a");
    else if (b)   $display("b");
    else if (c)   $display("c");
    @(e) $display("resumed");
  end

  initial #0 -> e;
endmodule
