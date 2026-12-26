// The size of a randc array may appear in solve...before.
module t;
  class C;
    randc bit [1:0] a[];
    rand bit [1:0] x;
    constraint sizes { a.size inside {1, 2}; }
    constraint order { solve a.size before x; }
  endclass

  C c;
  bit solved = 1, size_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      if (!c.randomize()) solved = 0;
      if (c.a.size() != 1 && c.a.size() != 2) size_ok = 0;
    end
    verdict("every call", solved);
    verdict("size", size_ok);
  end
endmodule
