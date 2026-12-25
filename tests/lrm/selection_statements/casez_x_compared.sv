// 12.5.1: in casez an x bit is no do-not-care, in the expression or in an item:
// it matches x and neither 0 nor 1.
module top;
  task check(logic [3:0] v);
    casez (v)
      4'b1x0?: $display("%b: x item", v);
      4'b100?: $display("%b: 0 item", v);
      4'b110?: $display("%b: 1 item", v);
      default: $display("%b: default", v);
    endcase
  endtask

  initial begin
    check(4'b1x00);
    check(4'b1000);
    check(4'b1100);
    check(4'b10x0);
  end
endmodule
