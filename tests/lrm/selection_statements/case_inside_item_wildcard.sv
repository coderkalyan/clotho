// 12.5.4: x and z bits of an item are do-not-cares. The legal counterpart of
// casez_inside.
module top;
  logic [3:0] v = 4'b1101;
  initial
    case (v) inside 4'b1?0x: $display("match"); default: $display("default"); endcase
endmodule
