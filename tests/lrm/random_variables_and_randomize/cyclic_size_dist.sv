// dist may be applied to the size of a randc array.
module t;
  class C;
    randc bit [1:0] a[];
    constraint sizes { a.size dist { 1 := 1, 3 := 1 }; }
  endclass

  C c;
  bit one, three, other;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      void'(c.randomize());
      if (c.a.size() == 1) one = 1;
      else if (c.a.size() == 3) three = 1;
      else other = 1;
    end
    verdict("sizes 1 and 3", one && three && !other);
  end
endmodule
