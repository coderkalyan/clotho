// Stricter than ports, which join a wire to a wand without a warning.
module top;
  wire w;
  wand a;
  alias w = a;
endmodule
