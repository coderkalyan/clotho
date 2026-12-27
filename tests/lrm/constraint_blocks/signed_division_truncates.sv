// Signed integer division truncates toward zero (11.4.3). For 4-bit signed s, s / 2 == -1 holds
// for -3 (1101, -3 / 2 is -1) and -2 (1110), and for no other value: -4 / 2 is -2, -1 / 2 is 0.
// Solutions: 13 and 14 as bit patterns.
module t;
  class D;
    rand bit signed [3:0] s;
    constraint k { s / 4'sd2 == -4'sd1; }
  endclass

  initial begin
    automatic D d = new;
    bit seen[16];
    repeat (300) begin
      void'(d.randomize());
      seen[d.s & 4'hf] = 1;
    end
    $write("div:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
