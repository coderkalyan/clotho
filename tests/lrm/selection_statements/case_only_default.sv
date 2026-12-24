// 12.5: a default may be the only item. The legal counterpart of case_no_items
// and case_two_defaults.
module top;
  logic [1:0] a = 2;
  initial
    case (a) default: $display("default"); endcase
endmodule
