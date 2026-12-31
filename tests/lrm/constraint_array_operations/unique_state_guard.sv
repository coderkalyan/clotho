// Equal state members make a unique constraint false, which a random condition above it can
// therefore not take (18.5.4, 18.5.5).
module t;
  class C;
    rand bit b;
    rand bit [3:0] x;
    bit [3:0] s[2] = '{4, 4};
    constraint c { b -> unique {x, s}; }
  endclass

  C c;
  bit failed, taken;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.b) taken = 1;
    end
    $display("failed: %0d, condition taken: %0d", failed, taken);
  end
endmodule
