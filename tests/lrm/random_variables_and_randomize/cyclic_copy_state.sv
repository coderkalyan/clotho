// A shallow copy takes over the cyclic state. After that, the original and the
// copy each finish the cycle on their own.
module t;
  class C;
    randc bit [9:0] x;
    constraint four { x < 4; }
  endclass

  C a, b;
  bit [3:0] start, seen;
  bit copy_ok = 1, original_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      a = new;
      start = '0;
      repeat (2) begin
        void'(a.randomize());
        start[a.x] = 1;
      end
      b = new a;

      seen = start;
      repeat (2) begin
        void'(b.randomize());
        seen[b.x] = 1;
      end
      if (seen != 4'b1111) copy_ok = 0;

      seen = start;
      repeat (2) begin
        void'(a.randomize());
        seen[a.x] = 1;
      end
      if (seen != 4'b1111) original_ok = 0;
    end
    verdict("copy", copy_ok);
    verdict("original", original_ok);
  end
endmodule
