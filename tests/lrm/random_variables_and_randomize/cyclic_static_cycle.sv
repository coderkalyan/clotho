// A static randc variable has one cycle for all objects of the class and of
// classes derived from it.
module t;
  class B;
    static randc bit [9:0] y;
    constraint four { y < 4; }
  endclass

  class D extends B;
  endclass

  B a, b;
  D d;
  bit [3:0] seen;
  bit same_ok = 1, derived_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    a = new;
    b = new;
    d = new;
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        void'(a.randomize());
        seen[a.y] = 1;
        void'(b.randomize());
        seen[b.y] = 1;
      end
      if (seen != 4'b1111) same_ok = 0;
    end
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        void'(a.randomize());
        seen[a.y] = 1;
        void'(d.randomize());
        seen[d.y] = 1;
      end
      if (seen != 4'b1111) derived_ok = 0;
    end
    verdict("two objects", same_ok);
    verdict("derived class", derived_ok);
  end
endmodule
