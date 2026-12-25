// An integer format converts a real as an assignment does: to the nearest
// integer, ties away from zero.
module top;
  initial begin
    $display("decimal %0d", 2.5);
    $display("negative %0d", -2.5);
    $display("hex %0h", 9.7);
  end
endmodule
