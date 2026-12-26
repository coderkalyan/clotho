// The size of a randc array is an ordinary random value and may repeat within
// three calls. The elements are cyclic, and a[0] exists in every call.
module t;
  class C;
    randc bit [1:0] a[];
    constraint sizes { a.size inside {[1:3]}; }
  endclass

  C c;
  bit [3:0] sizes_seen, seen;
  bit repeated, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      // 12 calls are 4 groups of 3 sizes and 3 cycles of a[0].
      sizes_seen = '0;
      seen = '0;
      for (int i = 0; i < 12; i++) begin
        void'(c.randomize());
        if (sizes_seen[c.a.size()]) repeated = 1;
        sizes_seen[c.a.size()] = 1;
        seen[c.a[0]] = 1;
        if (i % 3 == 2) sizes_seen = '0;
        if (i % 4 == 3) begin
          if (seen != 4'b1111) ok = 0;
          seen = '0;
        end
      end
    end
    verdict("size repeats", repeated);
    verdict("cycle of a[0]", ok);
  end
endmodule
