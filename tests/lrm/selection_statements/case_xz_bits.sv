// 12.5: every bit is compared, also in a value that has an x or z bit, and also
// when no item has one.
module top;
  task check(logic [1:0] v);
    case (v)
      2'b00:   $display("%b: 00", v);
      2'bx0:   $display("%b: x0", v);
      2'b1x:   $display("%b: 1x", v);
      2'b0z:   $display("%b: 0z", v);
      2'b0x:   $display("%b: 0x", v);
      default: $display("%b: default", v);
    endcase
  endtask

  task check_known(logic [1:0] v);
    case (v)
      2'b00:   $display("%b: known 00", v);
      2'b01:   $display("%b: known 01", v);
      default: $display("%b: known default", v);
    endcase
  endtask

  initial begin
    check(2'b0x);
    check_known(2'b0x);
    check_known(2'b0z);
  end
endmodule
