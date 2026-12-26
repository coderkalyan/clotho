// disable soft on a randc array discards a soft constraint on its size. With
// no other size constraint the array keeps its size.
module t;
  class C;
    randc bit [1:0] a[];
    constraint two { soft a.size == 2; }
    constraint discard { disable soft a; }
  endclass

  C c;
  bit solved = 1, kept = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.a = new[3];
    repeat (20) begin
      if (!c.randomize()) solved = 0;
      if (c.a.size() != 3) kept = 0;
    end
    verdict("every call", solved);
    verdict("size kept", kept);
  end
endmodule
