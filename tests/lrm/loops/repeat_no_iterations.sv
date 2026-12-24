// 12.7.2: a zero count runs nothing, and a negative count or one with any x or z
// bit is treated as zero.
module t;
  int n;
  logic [3:0] u;

  initial begin
    repeat (0) $display("zero ran");
    n = -2;
    repeat (n) begin
      $display("negative ran");
      break;
    end
    u = 'x;
    repeat (u) $display("x ran");
    u = 'z;
    repeat (u) $display("z ran");
    u = 4'b001x;
    repeat (u) $display("partly x ran");
    $display("done");
  end
endmodule
