// 18.17.1: probability is exactly proportional to weight. Unlike in randcase,
// the sum does not wrap at the width of the weights, whatever that is.
module top;
  bit [63:0] w;
  int n[2];

  function bit near(int got, int want);
    return got > want - 200 && got < want + 200;
  endfunction

  function void report(string label, int want0, int want1);
    if (near(n[0], want0) && near(n[1], want1))
      $display("%s: shares right", label);
    else
      $display("%s: %0d %0d, want about %0d %0d", label, n[0], n[1], want0, want1);
    n[0] = 0;
    n[1] = 0;
  endfunction

  initial begin
    repeat (3000)
      randsequence (pick)
        pick : { n[0]++; } := (8'd200) | { n[1]++; } := (8'd100) ;
      endsequence
    report("sum over 8 bits", 2000, 1000);

    w = 64'd1 << 62;
    repeat (4000)
      randsequence (pick)
        pick : { n[0]++; } := (3 * w) | { n[1]++; } := (2 * w) ;
      endsequence
    report("sum over 64 bits", 2400, 1600);
  end
endmodule
