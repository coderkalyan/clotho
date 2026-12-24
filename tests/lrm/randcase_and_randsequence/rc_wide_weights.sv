// 18.16: weights and random numbers may need more than 32 bits, and more than
// 64. The shares are weight / sum there too.
module top;
  bit [63:0] a, b;
  bit [64:0] c, d, e;
  bit [99:0] f, g;
  int n[3];

  function bit near(int got, int want);
    return got > want - 200 && got < want + 200;
  endfunction

  function void report(string label, int want0, int want1, int want2);
    if (near(n[0], want0) && near(n[1], want1) && near(n[2], want2))
      $display("%s: shares right", label);
    else
      $display("%s: %0d %0d %0d, want about %0d %0d %0d", label,
               n[0], n[1], n[2], want0, want1, want2);
    n[0] = 0;
    n[1] = 0;
    n[2] = 0;
  endfunction

  initial begin
    a = 64'd3 << 40;
    b = 64'd2 << 40;
    repeat (4000)
      randcase
        a : n[0]++;
        b : n[1]++;
      endcase
    report("64 bits", 2400, 1600, 0);

    // Each weight fits in 64 bits, but the sum does not.
    c = 65'd1 << 63;
    d = 65'd1 << 63;
    e = 65'd1 << 62;
    repeat (4000)
      randcase
        c : n[0]++;
        d : n[1]++;
        e : n[2]++;
      endcase
    report("65 bits", 1600, 1600, 800);

    f = 100'd3 << 97;
    g = 100'd2 << 97;
    repeat (4000)
      randcase
        f : n[0]++;
        g : n[1]++;
      endcase
    report("100 bits", 2400, 1600, 0);
  end
endmodule
