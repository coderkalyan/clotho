// 18.16: weights are arbitrary expressions, evaluated at each execution. A
// branch with weight zero is never taken, wherever it stands.
module top;
  int w[3], n[3];

  initial
    for (int i = 0; i < 3; i++) begin
      for (int j = 0; j < 3; j++) begin
        w[j] = 0;
        n[j] = 0;
      end
      w[i] = 7;
      repeat (50)
        randcase
          w[0] : n[0]++;
          w[1] : n[1]++;
          w[2] : n[2]++;
        endcase
      $display("weight in branch %0d: %0d %0d %0d", i, n[0], n[1], n[2]);
    end
endmodule
