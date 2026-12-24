// 9.2.2.3: always_latch is triggered at time zero and has the sensitivity list of
// always_comb, which includes what a called function reads.
module top;
  logic en = 1;
  int d = 5;
  int q;

  function int get();
    return d;
  endfunction

  always_latch if (en) q = get();

  initial begin
    #1 $display("time zero: q=%0d", q);
    d = 6;
    #1 $display("open: q=%0d", q);
    en = 0;
    #1 d = 7;
    #1 $display("closed: q=%0d", q);
    en = 1;
    #1 $display("open again: q=%0d", q);
  end
endmodule
