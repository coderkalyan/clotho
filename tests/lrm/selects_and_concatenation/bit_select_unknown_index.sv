// 11.5.1: one x or z bit makes the whole address invalid, though every bit the
// address could mean holds 1.
module t;
  logic [7:0] v = 8'hFF;
  logic [3:0] i;
  initial begin
    i = 4'bxxxx;
    $display("all x %b", v[i]);
    i = 4'b00x0;
    $display("one x %b", v[i]);
    i = 4'b000z;
    $display("one z %b", v[i]);
  end
endmodule
