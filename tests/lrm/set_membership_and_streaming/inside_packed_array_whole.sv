// 11.4.13: only unpacked arrays are traversed; a packed array is one member.
module top;
  logic [1:0][3:0] member = 8'h23;
  logic [7:0] a;
  initial begin
    a = 8'h03;
    $display("element %b", a inside {member});
    a = 8'h23;
    $display("whole %b", a inside {member});
  end
endmodule
