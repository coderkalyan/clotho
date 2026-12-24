// 12.5.4: matching is asymmetric: an x or z bit of the case expression is no
// do-not-care. A comparison with a range or a value then gives x, which is no
// match, and the search goes on.
module top;
  task check(logic [2:0] v);
    case (v) inside
      [4:7]:   $display("%b: range", v);
      3'b001:  $display("%b: 001", v);
      3'b0?1:  $display("%b: 0?1", v);
      default: $display("%b: default", v);
    endcase
  endtask

  initial begin
    check(3'b0x1);
    check(3'b0z1);
    check(3'bx01);
  end
endmodule
