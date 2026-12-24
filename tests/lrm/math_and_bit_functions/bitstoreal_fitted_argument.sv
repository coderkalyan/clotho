// 20.5, 6.12.1: $bitstoreal reads each x or z bit as 0, and extends or cuts its
// argument to 64 bits.
module top;
  logic [63:0] v;
  logic [31:0] n;
  logic [71:0] w;
  initial begin
    v = 64'h3ffx00000000000z;
    $display("unknown bits %0.3f", $bitstoreal(v));
    n = 32'd1;
    $display("narrow %h", $realtobits($bitstoreal(n)));
    w = 72'hff4004000000000000;
    $display("wide %0.3f", $bitstoreal(w));
  end
endmodule
