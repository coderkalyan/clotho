// 11.4.13: x and z on the left are not do-not-cares; they give 1'bx unless another member matches.
module top;
  logic [2:0] val;
  wire r;
  assign r = 3'bz11 inside {3'b1?1, 3'b011};
  initial begin
    val = 3'b1x1;
    $display("x %b", val inside {3'b101});
    $display("x then mismatch %b", val inside {3'b101, 3'b010});
    $display("x then match %b", val inside {3'b101, 3'b1?1});
    $display("match then x %b", val inside {3'b1?1, 3'b101});
    val = 3'b1z1;
    $display("z %b", val inside {3'b111});
    #1 $display("net %b", r);
  end
endmodule
