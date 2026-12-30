// An enumeration is not equivalent to its base type (6.22.2).
module t;
  typedef enum bit [1:0] {RED = 0, GREEN = 1, BLUE = 3} color_t;

  class C;
    rand color_t e;
    rand bit [1:0] f;
    constraint u { unique {e, f}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.e == c.f);
  end
endmodule
