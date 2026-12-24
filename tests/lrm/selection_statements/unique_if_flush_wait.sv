// 12.4.2.1: a pending report is discarded when the process resumes from a wait
// statement. The NBA region that resumes it still precedes the Observed region.
module top;
  logic a = 0, b = 0;
  logic go = 0;

  initial begin
    unique if (a) $display("a");
    else if (b)   $display("b");
    wait (go) $display("resumed");
  end

  initial go <= 1;
endmodule
