// The arithmetic right shift of a signed operand fills with its sign bit (11.4.10). For 4-bit
// signed s, (s >>> 1) == -1 holds for -2 (1110 shifts to 1111) and -1 (1111), and for no other
// value: -3 (1101) shifts to 1110, which is -2. Solutions: 14 and 15 as bit patterns.
module t;
  class S;
    rand bit signed [3:0] s;
    constraint k { (s >>> 1) == -4'sd1; }
  endclass

  initial begin
    automatic S t = new;
    bit seen[16];
    repeat (300) begin
      void'(t.randomize());
      seen[t.s & 4'hf] = 1;
    end
    $write("shift:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
