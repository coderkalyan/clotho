// A member of an unpacked structure is a variable, unlike one of a packed structure (18.5.4).
module t;
  typedef struct { bit [1:0] f, g; } pair_t;

  class C;
    pair_t p;
    rand bit [1:0] b;
    constraint u { unique {p.f, b}; }
  endclass

  C c;
  bit failed, equal;

  initial begin
    c = new;
    c.p.f = 2;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.p.f == c.b) equal = 1;
    end
    $display("failed: %0d, can be equal: %0d", failed, equal);
  end
endmodule
