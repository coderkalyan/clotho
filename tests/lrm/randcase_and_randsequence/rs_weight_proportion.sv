// 18.17.1: probability is proportional to weight, also for weights over 32 bits
// and for signed ones, which count as unsigned.
module top;
  bit [63:0] w;
  byte s;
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
    w = 64'd1 << 40;
    repeat (4000)
      randsequence (pick)
        pick : { n[0]++; } := (3 * w) | { n[1]++; } := (2 * w) ;
      endsequence
    report("weights over 32 bits", 2400, 1600);

    // As an unsigned byte, -100 is 156.
    s = -100;
    repeat (3000)
      randsequence (pick)
        pick : { n[0]++; } := s | { n[1]++; } := 156 ;
      endsequence
    report("signed weight", 1500, 1500);
  end
endmodule
