// 18.17, 18.17.1: one of the production lists separated by | is generated.
// Without weights each counts as 1.
module top;
  int n[3];

  function void share(int i);
    if (n[i] > 800 && n[i] < 1200)
      $display("list %0d has its share", i);
    else
      $display("list %0d generated %0d times, want about 1000", i, n[i]);
  endfunction

  initial begin
    repeat (3000)
      randsequence (pick)
        pick : { n[0]++; } | { n[1]++; } | { n[2]++; } ;
      endsequence
    share(0);
    share(1);
    share(2);
    $display("lists generated: %0d", n[0] + n[1] + n[2]);
  end
endmodule
