// 18.4: in a rand unpacked structure the members declared rand or randc are
// random and the others are state. A structure not declared rand is all state.
typedef struct {
  randc bit [3:0] addr;
  int crc;
  rand byte data [];
} header_t;

class C;
  rand header_t h1;
  header_t h2;
endclass

module top;
  C p = new;
  bit [15:0] seen;
  int ok;

  initial begin
    p.h1.crc = 77;
    p.h1.data = new [3];
    p.h2.addr = 3;
    repeat (16) begin
      ok += p.randomize();
      seen[p.h1.addr] = 1;
    end
    $display("ok=%0d addr=%h crc=%0d size=%0d", ok, seen, p.h1.crc,
             p.h1.data.size());
    ok = p.randomize() with { h1.data[1] == 9; };
    $display("rand member: ok=%0d data[1]=%0d", ok, p.h1.data[1]);
    ok = p.randomize() with { h1.crc == 78; };
    $display("plain member: ok=%0d crc=%0d", ok, p.h1.crc);
    ok = p.randomize() with { h2.addr == 4; };
    $display("plain structure: ok=%0d addr=%0d", ok, p.h2.addr);
  end
endmodule
