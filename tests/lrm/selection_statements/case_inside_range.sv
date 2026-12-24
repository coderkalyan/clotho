// 12.5.4: an item may be a range. The legal counterpart of case_range_item.
module top;
  logic [3:0] v = 8;
  initial
    case (v) inside [7:9]: $display("in"); default: $display("out"); endcase
endmodule
