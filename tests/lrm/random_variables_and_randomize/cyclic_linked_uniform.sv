// The first call picks uniformly among the 17 legal pairs of two linked randc
// variables, so x is 1 with probability 1/17. Choosing x first gives 1/2.
module t;
  class C;
    randc bit x;
    randc bit [3:0] y;
    constraint link { x -> y == 0; }
  endclass

  C c;
  int n;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (200) begin
      c = new;
      void'(c.randomize());
      if (c.x) n++;
    end
    // Mean 11.8 of 200.
    verdict("x rarely 1", n < 50);
  end
endmodule
