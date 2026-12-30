// A state guard is evaluated at each call. A unique group under a false one is eliminated,
// and the else branch holds instead (18.5.6, 18.5.12).
module t;
  class C;
    rand bit a, b;
    bit on;
    constraint u { if (on) unique {a, b}; else a == b; }
  endclass

  C c;
  bit bad;

  initial begin
    c = new;
    for (int round = 0; round < 4; round++) begin
      c.on = round[0];
      bad = 0;
      repeat (50) if (c.randomize() != 1 || (c.a != c.b) != c.on) bad = 1;
      $display("guard %0d wrong: %0d", c.on, bad);
    end
  end
endmodule
