// The last value of one cycle may be the first value of the next.
module t;
  class C;
    randc bit [9:0] x;
    constraint three { x < 3; }
  endclass

  C c;
  int last;
  bit repeated;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    last = -1;
    repeat (200) begin
      void'(c.randomize());
      if (int'(c.x) == last) repeated = 1;
      void'(c.randomize());
      void'(c.randomize());
      last = c.x;
    end
    verdict("repeat across cycles", repeated);
  end
endmodule
