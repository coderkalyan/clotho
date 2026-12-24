// A lone name inherits the same anonymous enum, not a second one with the same
// labels, and a named array type with the dimension inside that type.
typedef logic [3:0] arr_t [0:1];

module m(output enum logic [1:0] {IDLE, RUN} s, t, output arr_t x, y);
  initial begin
    s = RUN;
    t = s;
    $display("enum %s", t.name());
    $display("array type %0d bits", $bits(y));
  end
endmodule

module top;
  m u();
endmodule
