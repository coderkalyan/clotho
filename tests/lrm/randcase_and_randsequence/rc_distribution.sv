// 18.16: a branch is taken with probability weight / sum of weights.
module top;
  int n[3];

  function void share(int i, int want);
    if (n[i] > want - 300 && n[i] < want + 300)
      $display("branch %0d has its share", i);
    else
      $display("branch %0d taken %0d times, want about %0d", i, n[i], want);
  endfunction

  initial begin
    repeat (8000)
      randcase
        3 : n[0]++;
        1 : n[1]++;
        4 : n[2]++;
      endcase
    share(0, 3000);
    share(1, 1000);
    share(2, 4000);
  end
endmodule
