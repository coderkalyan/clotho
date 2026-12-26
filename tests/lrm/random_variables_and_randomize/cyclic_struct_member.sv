// A randc member of a rand unpacked structure is random-cyclic.
module t;
  typedef struct {
    randc bit [9:0] addr;
    int crc;
  } header_s;

  class C;
    rand header_s h;
    constraint on_addr { h.addr < 4; }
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
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.h.addr] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
