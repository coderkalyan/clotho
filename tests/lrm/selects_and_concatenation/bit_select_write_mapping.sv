// 11.5.1: a write addresses bits by the declaration just as a read does. The
// whole vector is printed, so a wrong mapping cannot hide behind a read.
module t;
  logic [2:17] up   = 16'h0000;
  logic [3:-4] down = 8'h00;
  int          i;
  initial begin
    i = 3;
    up[i] = 1'b1;
    $display("up[3] %b", up);
    i = -2;
    down[i] = 1'b1;
    $display("down[-2] %b", down);
  end
endmodule
