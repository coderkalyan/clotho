// A 32-bit randc variable cycles over four values at the ends of its range.
module t;
  class C;
    randc bit [31:0] x;
    constraint ends {
      x inside {32'h0000_0000, 32'h7fff_ffff, 32'h8000_0000, 32'hffff_ffff};
    }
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
          32'h0000_0000: seen[0] = 1;
          32'h7fff_ffff: seen[1] = 1;
          32'h8000_0000: seen[2] = 1;
          32'hffff_ffff: seen[3] = 1;
          default: ok = 0;
        endcase
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
