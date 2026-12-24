// 18.3, 18.4: a rand enum member of an unpacked structure gets only named
// constants. The exemption in 18.4 is for packed types.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;
typedef struct { rand ab_e e; } us_t;

class C;
  rand us_t s;
endclass

module top;
  C p = new;
  int ok, outside_set;

  initial begin
    repeat (40) begin
      ok += p.randomize();
      if (p.s.e != A && p.s.e != B) outside_set++;
    end
    $display("ok=%0d outside=%0d", ok, outside_set);
  end
endmodule
