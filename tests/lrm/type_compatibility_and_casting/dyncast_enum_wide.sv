// $cast to an enum wider than 64 bits compares all the bits.
module top;
  typedef enum bit [99:0] {ONE = 1, TOP = 100'h8_00000000_00000000_00000001} wide_t;
  wide_t w = ONE;
  int ok;
  initial begin
    ok = $cast(w, 100'h4_00000000_00000000_00000001);
    $display("outside %0d %b", ok, w == ONE);
    ok = $cast(w, 100'h8_00000000_00000000_00000001);
    $display("member %0d %b", ok, w == TOP);
  end
endmodule
