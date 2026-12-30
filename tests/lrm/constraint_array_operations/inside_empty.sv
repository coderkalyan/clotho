// An empty array adds no value to the set of inside. When it is the whole set, inside finds no
// match and gives 0 (11.4.13).
module t;
  class C;
    rand bit hit;
    rand bit [3:0] x, y;
    bit [3:0] q[$];
    constraint alone { hit == (x inside {q}); }
    constraint beside { y inside {q, 5}; }
  endclass

  C c;
  bit failed, any_hit, other;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.hit) any_hit = 1;
      if (c.y != 5) other = 1;
    end
    $display("failed: %0d", failed);
    $display("empty set matches: %0d", any_hit);
    $display("value other than 5: %0d", other);
  end
endmodule
