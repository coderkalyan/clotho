// 23.3.2.3: .name needs equivalent types. An enum is not equivalent to a vector of its base
// type (6.22.2).
module top;
  enum logic [1:0] {IDLE, BUSY} s = BUSY;
  show u(.s);
endmodule

module show(input logic [1:0] s);
endmodule
