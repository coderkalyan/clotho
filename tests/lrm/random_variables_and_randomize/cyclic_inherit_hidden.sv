// A randc variable that hides an inherited one of the same name is a separate
// variable. Each has its own cycle over its own permitted values.
module t;
  class B;
    randc bit [9:0] x;
    constraint base_x { x < 3; }
  endclass

  class D extends B;
    randc bit [9:0] x;
    constraint derived_x { x < 4; }
  endclass

  B h;
  D d;
  bit [3:0] seen_b, seen_d;
  bit base_ok = 1, derived_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    h = d;
    repeat (50) begin
      seen_b = '0;
      seen_d = '0;
      // 12 calls are 4 cycles of the base variable and 3 of the derived one.
      for (int i = 0; i < 12; i++) begin
        void'(d.randomize());
        seen_b[h.x] = 1;
        seen_d[d.x] = 1;
        if (i % 3 == 2) begin
          if (seen_b != 4'b0111) base_ok = 0;
          seen_b = '0;
        end
        if (i % 4 == 3) begin
          if (seen_d != 4'b1111) derived_ok = 0;
          seen_d = '0;
        end
      end
    end
    verdict("base variable", base_ok);
    verdict("derived variable", derived_ok);
  end
endmodule
