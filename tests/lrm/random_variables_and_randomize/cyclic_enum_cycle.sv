// A randc variable of an enum type cycles over the named constants.
module t;
  typedef enum int { RED = -5, GREEN = 0, BLUE = 100000 } color_e;

  class C;
    randc color_e e;
  endclass

  C c;
  bit [2:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        case (c.e)
          RED: seen[0] = 1;
          GREEN: seen[1] = 1;
          BLUE: seen[2] = 1;
          default: ok = 0;
        endcase
      end
      if (seen != 3'b111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
