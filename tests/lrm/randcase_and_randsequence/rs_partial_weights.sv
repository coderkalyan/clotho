// 18.17.1: probability is proportional to weight, and a list without a weight
// counts as 1 beside lists that have one.
module top;
  int n[2];

  function void share(int i, int want);
    if (n[i] > want - 300 && n[i] < want + 300)
      $display("list %0d has its share", i);
    else
      $display("list %0d generated %0d times, want about %0d", i, n[i], want);
  endfunction

  initial begin
    repeat (8000)
      randsequence (pick)
        pick : a := 3 | b ;
        a    : { n[0]++; } ;
        b    : { n[1]++; } ;
      endsequence
    share(0, 6000);
    share(1, 2000);
  end
endmodule
