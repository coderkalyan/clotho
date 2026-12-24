// 18.16: each summand is unsigned, and the sum has the maximum precision of
// the weights, wherever the widest one stands.
module top;
  byte a, b;
  longint s;
  int n[3];

  function bit near(int got, int want);
    return got > want - 150 && got < want + 150;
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
    // 8'h9c is 156 and the sum 2459.
    a = 99;
    b = 0;
    repeat (4000)
      randcase
        a ^ ~b   : n[0]++;
        12'd2048 : n[1]++;
        8'd255   : n[2]++;
      endcase
    report("byte in 12 bits", 254, 3331, 415);

    // 6 to 1.
    s = 64'hc000_0000_0000_0000;
    repeat (3500)
      randcase
        s                       : n[0]++;
        64'h2000_0000_0000_0000 : n[1]++;
      endcase
    report("longint in 64 bits", 3000, 500, 0);

    // 3 to 1.
    repeat (4000)
      randcase
        s                        : n[0]++;
        100'h4000_0000_0000_0000 : n[1]++;
      endcase
    report("longint in 100 bits", 3000, 1000, 0);
  end
endmodule
