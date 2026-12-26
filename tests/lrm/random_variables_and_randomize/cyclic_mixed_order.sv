// randc is solved before rand: the first value of y is 0 or 1 with probability
// 1/2, although only one of the 17 legal pairs has y == 1.
module t;
  class C;
    rand bit [3:0] x;
    randc bit y;
    constraint link { y -> x == 0; }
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
      if (c.y) n++;
    end
    // Mean 100 of 200, standard deviation 7.1.
    verdict("y evenly 1", n > 50 && n < 150);
  end
endmodule
