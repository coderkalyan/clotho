// 12.5, Syntax 12-3: inside may follow case only, not casez or casex.
module top;
  logic [3:0] v = 4'b1101;
  initial
    casez (v) inside 4'b1?0x: $display("match"); default: $display("default"); endcase
endmodule
