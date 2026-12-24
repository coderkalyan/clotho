// 11.4.13: an x or z bit in a member is a do-not-care, whatever the left bit is.
module top;
  logic [2:0] val;
  logic [2:0] member = 3'b1x1;
  task check(logic [2:0] v);
    val = v;
    $display("%b literal %b variable %b", val, val inside {3'b1?1}, val inside {member});
  endtask
  initial begin
    check(3'b101);
    check(3'b111);
    check(3'b1x1);
    check(3'b1z1);
    check(3'b001);
  end
endmodule
