// A signed randc variable cycles over a range that crosses zero.
module t;
  class C;
    randc int x;
    constraint range { x >= -2; x < 2; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        case (c.x)
          -2: seen[0] = 1;
          -1: seen[1] = 1;
          0: seen[2] = 1;
          1: seen[3] = 1;
          default: ok = 0;
        endcase
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
