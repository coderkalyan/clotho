// 12.5.2: a constant case expression with variable items, as in the LRM's
// priority encoder. The order of the items decides, not that of the bits.
// The default has no colon (Syntax 12-3).
module top;
  task check(logic [3:0] encode);
    case (1)
      encode[1]: $display("%b: line 1", encode);
      encode[2]: $display("%b: line 2", encode);
      encode[0]: $display("%b: line 0", encode);
      default    $display("%b: none", encode);
    endcase
  endtask

  initial begin
    check(4'b0110);
    check(4'b0101);
    check(4'b1001);
    check(4'b1000);
  end
endmodule
