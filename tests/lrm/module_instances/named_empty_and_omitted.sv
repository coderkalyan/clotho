// 23.3.2.2: an empty named connection leaves the port unconnected even if it has a
// default value. A port left out takes its default value, or is unconnected.
module top;
  show u(.empty());
  initial #1 $display("omitted=%h empty=%h plain=%h", u.omitted, u.empty, u.plain);
endmodule

module show(input wire [7:0] omitted = 8'hAA, input wire [7:0] empty = 8'hBB,
            input wire [7:0] plain);
endmodule
