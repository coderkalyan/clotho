// $cast to an enum succeeds for its members only; as a function it returns 0 and assigns nothing.
module top;
  typedef enum {red, green, blue, yellow, white, black} colors_t;
  typedef enum {LO = 1, HI = 4} gap_t;
  colors_t col;
  gap_t gap = LO;
  int ok;
  initial begin
    ok = $cast(col, 2 + 3);
    $display("member %0d %0d", ok, col);
    ok = $cast(col, 2 + 8);
    $display("outside %0d %0d", ok, col);
    ok = $cast(gap, 2);
    $display("gap %0d %0d", ok, gap);
    ok = $cast(gap, 4);
    $display("end %0d %0d", ok, gap);
  end
endmodule
