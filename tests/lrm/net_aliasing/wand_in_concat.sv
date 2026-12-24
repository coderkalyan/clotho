// The net type rule holds for each net of a concatenation: a meets p[0].
module top;
  wire [1:0] p;
  wire w;
  wand a;
  alias p = {w, a};
endmodule
